// monitor.c - Version final: sincronizacion incremental, daemon y logging
// Uso: ./monitor <directorio_origen> <directorio_backup> [--daemon]

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/mman.h>
#include <semaphore.h>
#include <dirent.h>
#include <errno.h>
#include <time.h>
#include <limits.h>

#define MAX_ARCHIVOS 1024
#define MAX_RUTA 4096
#define NUM_WORKERS 2
#define TAMANO_BUFFER 4096
#define NOMBRE_SHM "/minisync_stats"
#define NOMBRE_SEM "/minisync_sem"
#define FIFO_PATH "/tmp/minisync_log.fifo"
#define LOG_FILE "sync.log"
#define INTERVALO_SEGUNDOS 5

// ---------- Estructuras ----------

struct stats {
    long archivos_copiados;
    long bytes_copiados;
    long errores;
};

typedef struct {
    char ruta[MAX_RUTA];
    off_t tamano;
    time_t mtime;
} EstadoArchivo;

// Estado del ultimo escaneo, para comparar en la siguiente vuelta
EstadoArchivo estadoAnterior[MAX_ARCHIVOS];
int totalAnterior = 0;

EstadoArchivo estadoActual[MAX_ARCHIVOS];
int totalActual = 0;

char listaCambios[MAX_ARCHIVOS][MAX_RUTA];
int totalCambios = 0;

// ---------- Escaneo recursivo (guarda rutas RELATIVAS + metadatos) ----------
void escanear(const char *base, const char *subruta) {
    char rutaAbsoluta[MAX_RUTA];
    if (strlen(subruta) == 0)
        snprintf(rutaAbsoluta, sizeof(rutaAbsoluta), "%s", base);
    else
        snprintf(rutaAbsoluta, sizeof(rutaAbsoluta), "%s/%s", base, subruta);

    DIR *dir = opendir(rutaAbsoluta);
    if (dir == NULL) {
        perror(rutaAbsoluta);
        return;
    }

    struct dirent *entrada;
    while ((entrada = readdir(dir)) != NULL) {
        if (strcmp(entrada->d_name, ".") == 0 || strcmp(entrada->d_name, "..") == 0)
            continue;

        char nuevaRelativa[MAX_RUTA];
        if (strlen(subruta) == 0)
            snprintf(nuevaRelativa, sizeof(nuevaRelativa), "%s", entrada->d_name);
        else
            snprintf(nuevaRelativa, sizeof(nuevaRelativa), "%s/%s", subruta, entrada->d_name);

        char rutaCompleta[MAX_RUTA];
        snprintf(rutaCompleta, sizeof(rutaCompleta), "%s/%s", base, nuevaRelativa);

        struct stat info;
        if (lstat(rutaCompleta, &info) == -1) {
            perror(rutaCompleta);
            continue;
        }

        if (S_ISDIR(info.st_mode)) {
            escanear(base, nuevaRelativa);
        } else {
            if (totalActual < MAX_ARCHIVOS) {
		snprintf(estadoActual[totalActual].ruta, MAX_RUTA, "%s", nuevaRelativa);
                estadoActual[totalActual].tamano = info.st_size;
                estadoActual[totalActual].mtime = info.st_mtime;
                totalActual++;
            }
        }
    }
    closedir(dir);
}

// ---------- Compara estadoActual contra estadoAnterior, llena listaCambios ----------
void detectarCambios(void) {
    totalCambios = 0;

    for (int i = 0; i < totalActual; i++) {
        int encontrado = 0;

        for (int j = 0; j < totalAnterior; j++) {
            if (strcmp(estadoActual[i].ruta, estadoAnterior[j].ruta) == 0) {
                encontrado = 1;
                // Archivo existia antes: comparamos mtime y tamano
                if (estadoActual[i].mtime != estadoAnterior[j].mtime ||
                    estadoActual[i].tamano != estadoAnterior[j].tamano) {
                    if (totalCambios < MAX_ARCHIVOS) {
			snprintf(listaCambios[totalCambios], MAX_RUTA, "%s", estadoActual[i].ruta);
                        totalCambios++;
                    }
                }
                break;
            }
        }

        if (!encontrado) {
            // Archivo nuevo, no existia en el escaneo anterior
            if (totalCambios < MAX_ARCHIVOS) {
		snprintf(listaCambios[totalCambios], MAX_RUTA, "%s", estadoActual[i].ruta);
                totalCambios++;
            }
        }
    }
}

// ---------- Crea recursivamente los directorios padre de una ruta ----------
void crearDirectoriosPadre(const char *rutaArchivo) {
    char tmp[MAX_RUTA];
    snprintf(tmp, sizeof(tmp), "%s", rutaArchivo);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(tmp, 0755);
            *p = '/';
        }
    }
}

// ---------- Copia de archivos usando E/S de bajo nivel ----------
int copiarArchivo(const char *origen, const char *destino, long *bytesCopiadosOut) {
    int fdOrigen, fdDestino;
    char buffer[TAMANO_BUFFER];
    ssize_t bytesLeidos;
    long totalBytes = 0;

    fdOrigen = open(origen, O_RDONLY);
    if (fdOrigen == -1) return -1;

    struct stat infoOrigen;
    if (fstat(fdOrigen, &infoOrigen) == -1) { close(fdOrigen); return -1; }

    crearDirectoriosPadre(destino);

    fdDestino = open(destino, O_WRONLY | O_CREAT | O_TRUNC, infoOrigen.st_mode);
    if (fdDestino == -1) { close(fdOrigen); return -1; }

    while ((bytesLeidos = read(fdOrigen, buffer, TAMANO_BUFFER)) > 0) {
        if (write(fdDestino, buffer, bytesLeidos) != bytesLeidos) {
            close(fdOrigen); close(fdDestino);
            return -1;
        }
        totalBytes += bytesLeidos;
    }

    fsync(fdDestino);
    close(fdOrigen);
    close(fdDestino);

    *bytesCopiadosOut = totalBytes;
    return 0;
}

// ---------- Envia una linea de texto a la FIFO de logging ----------
void enviarLog(const char *mensaje) {
    int fd = open(FIFO_PATH, O_WRONLY);
    if (fd == -1) return; // si el logger no esta listo, simplemente no logueamos esta linea
    char linea[MAX_RUTA + 64];
    snprintf(linea, sizeof(linea), "%s\n", mensaje);
	if (write(fd, linea, strlen(linea)) == -1) {
    		// No es critico si falla un mensaje de log individual
	}
    close(fd);
}

// ---------- Codigo que ejecuta cada WORKER ----------
void codigoWorker(int idWorker, int pipeLectura, const char *dirOrigen, const char *dirBackup,
                   struct stats *estadisticas, sem_t *sem) {
    int copiados = 0;

    FILE *entrada = fdopen(pipeLectura, "r");
    if (entrada == NULL) {
        perror("fdopen");
        exit(1);
    }

    char linea[MAX_RUTA];
    while (fgets(linea, sizeof(linea), entrada) != NULL) {
        linea[strcspn(linea, "\n")] = '\0';

        char comando[16], rutaRelativa[MAX_RUTA];
        sscanf(linea, "%15s %s", comando, rutaRelativa);

        if (strcmp(comando, "COPIAR") == 0) {
            char origen[MAX_RUTA], destino[MAX_RUTA];
            snprintf(origen, sizeof(origen), "%s/%s", dirOrigen, rutaRelativa);
            snprintf(destino, sizeof(destino), "%s/%s", dirBackup, rutaRelativa);

            long bytes = 0;
            char logMsg[MAX_RUTA + 64];
            if (copiarArchivo(origen, destino, &bytes) == 0) {
                sem_wait(sem);
                estadisticas->archivos_copiados++;
                estadisticas->bytes_copiados += bytes;
                sem_post(sem);

                snprintf(logMsg, sizeof(logMsg), "copiado %s (%ld bytes) [worker %d]",
                         rutaRelativa, bytes, idWorker);
                enviarLog(logMsg);
                copiados++;
            } else {
                sem_wait(sem);
                estadisticas->errores++;
                sem_post(sem);

                snprintf(logMsg, sizeof(logMsg), "ERROR copiando %s [worker %d]",
                         rutaRelativa, idWorker);
                enviarLog(logMsg);
            }
        }
    }

    fclose(entrada);
    munmap(estadisticas, sizeof(struct stats));
    sem_close(sem);
    exit(0);
}

// ---------- Reparte listaCambios entre NUM_WORKERS y espera a que terminen ----------
void ejecutarCicloDeCopiado(const char *dirOrigen, const char *dirBackup,
                             struct stats *estadisticas, sem_t *sem) {
    if (totalCambios == 0) return;

    int pipes[NUM_WORKERS][2];
    pid_t pids[NUM_WORKERS];

    for (int i = 0; i < NUM_WORKERS; i++) {
        if (pipe(pipes[i]) == -1) { perror("pipe"); return; }

        pid_t pid = fork();
        if (pid == -1) { perror("fork"); return; }

        if (pid == 0) {
            close(pipes[i][1]);
            codigoWorker(i + 1, pipes[i][0], dirOrigen, dirBackup, estadisticas, sem);
        } else {
            close(pipes[i][0]);
            pids[i] = pid;
        }
    }

    for (int i = 0; i < totalCambios; i++) {
        int worker = i % NUM_WORKERS;
        char mensaje[MAX_RUTA + 16];
        snprintf(mensaje, sizeof(mensaje), "COPIAR %s\n", listaCambios[i]);
	if (write(pipes[worker][1], mensaje, strlen(mensaje)) == -1) {
	    perror("write pipe");
	}
    }

    for (int i = 0; i < NUM_WORKERS; i++) {
        close(pipes[i][1]);
    }

    for (int i = 0; i < NUM_WORKERS; i++) {
        int status;
        waitpid(pids[i], &status, 0);
    }
}

// ---------- Proceso Logger: lee de la FIFO y escribe al archivo de log ----------
void codigoLogger(void) {
    // Truco: abrimos la FIFO en O_RDWR (aunque solo leamos) para que SIEMPRE
    // haya al menos un escritor (nosotros mismos). Asi read() nunca devuelve
    // 0 por "no hay escritores", y el logger puede vivir para siempre
    // esperando mensajes de futuros workers.
    int fd = open(FIFO_PATH, O_RDWR);
    if (fd == -1) {
        perror("Logger: open FIFO");
        exit(1);
    }

    FILE *entrada = fdopen(fd, "r");
    FILE *log = fopen(LOG_FILE, "a");
    if (log == NULL) {
        perror("Logger: fopen log");
        exit(1);
    }
    setvbuf(log, NULL, _IOLBF, 0); // line-buffered: cada linea se escribe de inmediato

    char linea[MAX_RUTA + 64];
    while (fgets(linea, sizeof(linea), entrada) != NULL) {
        linea[strcspn(linea, "\n")] = '\0';

        time_t ahora = time(NULL);
        char fechaStr[32];
        strftime(fechaStr, sizeof(fechaStr), "%Y-%m-%d %H:%M:%S", localtime(&ahora));

        fprintf(log, "[%s] %s\n", fechaStr, linea);
        fflush(log);
    }

    fclose(entrada);
    fclose(log);
    exit(0);
}

// ---------- Convierte este proceso en un daemon ----------
void convertirEnDaemon(void) {
    pid_t pid = fork();
    if (pid < 0) { perror("fork daemon"); exit(1); }
    if (pid > 0) exit(0); // el padre original termina; el hijo continua en segundo plano

    if (setsid() < 0) { perror("setsid"); exit(1); }

	if (chdir("/") == -1) {
	    perror("chdir");
	}
    // Redirigimos entrada/salida estandar a /dev/null: un daemon no tiene terminal
    int devNull = open("/dev/null", O_RDWR);
    if (devNull != -1) {
        dup2(devNull, STDIN_FILENO);
        dup2(devNull, STDOUT_FILENO);
        dup2(devNull, STDERR_FILENO);
        if (devNull > STDERR_FILENO) close(devNull);
    }
}

int main(int argc, char *argv[]) {
    if (argc < 3) {
        fprintf(stderr, "Uso: %s <directorio_origen> <directorio_backup> [--daemon]\n", argv[0]);
        return 1;
    }

    int modoDaemon = (argc == 4 && strcmp(argv[3], "--daemon") == 0);

    // IMPORTANTE: resolvemos las rutas a ABSOLUTAS antes de que un posible
    // chdir("/") (modo daemon) invalide las rutas relativas que recibimos.
    char dirOrigen[MAX_RUTA], dirBackup[MAX_RUTA];
    if (realpath(argv[1], dirOrigen) == NULL) { perror("realpath origen"); return 1; }
    if (realpath(argv[2], dirBackup) == NULL) {
        // Si el backup aun no existe, lo creamos primero
        mkdir(argv[2], 0755);
        if (realpath(argv[2], dirBackup) == NULL) { perror("realpath backup"); return 1; }
    }

    // ---- Crear la FIFO de logging (ignoramos error si ya existe) ----
    if (mkfifo(FIFO_PATH, 0666) == -1 && errno != EEXIST) {
        perror("mkfifo");
        return 1;
    }

    // ---- Lanzar el proceso Logger ----
    pid_t pidLogger = fork();
    if (pidLogger == -1) { perror("fork logger"); return 1; }
    if (pidLogger == 0) {
        codigoLogger(); // nunca regresa
    }
    sleep(1); // pequena pausa para asegurar que el logger ya abrio la FIFO

    // ---- Memoria compartida para estadisticas ----
    int shmFd = shm_open(NOMBRE_SHM, O_CREAT | O_RDWR, 0666);
    if (shmFd == -1) { perror("shm_open"); return 1; }
    if (ftruncate(shmFd, sizeof(struct stats)) == -1) {
    	perror("ftruncate");
    	return 1;
	}
    struct stats *estadisticas = mmap(NULL, sizeof(struct stats),
                                       PROT_READ | PROT_WRITE, MAP_SHARED, shmFd, 0);
    if (estadisticas == MAP_FAILED) { perror("mmap"); return 1; }
    close(shmFd);
    memset(estadisticas, 0, sizeof(struct stats));

    // ---- Semaforo ----
    sem_t *sem = sem_open(NOMBRE_SEM, O_CREAT, 0666, 1);
    if (sem == SEM_FAILED) { perror("sem_open"); return 1; }

    // ---- Si corresponde, convertirse en daemon ANTES del bucle principal ----
    if (modoDaemon) {
        convertirEnDaemon();
    }

    enviarLog("Monitor iniciado");

    // ---- Bucle principal: escanear, detectar cambios, copiar, dormir ----
    while (1) {
        totalActual = 0;
        escanear(dirOrigen, "");

        detectarCambios();

        if (totalCambios > 0) {
            char resumen[64];
            snprintf(resumen, sizeof(resumen), "Ciclo: %d archivo(s) con cambios", totalCambios);
            enviarLog(resumen);

            ejecutarCicloDeCopiado(dirOrigen, dirBackup, estadisticas, sem);

            if (!modoDaemon) {
                printf("--- Estadisticas acumuladas ---\n");
                printf("Archivos copiados: %ld\n", estadisticas->archivos_copiados);
                printf("Bytes copiados: %ld\n", estadisticas->bytes_copiados);
                printf("Errores: %ld\n", estadisticas->errores);
                fflush(stdout);
            }
        }

        // Guardar el escaneo actual como "anterior" para la proxima vuelta
        memcpy(estadoAnterior, estadoActual, sizeof(EstadoArchivo) * totalActual);
        totalAnterior = totalActual;

        sleep(INTERVALO_SEGUNDOS);
    }

    // (No se llega aqui: el bucle es infinito. Un daemon real se detiene
    // enviando una senal, ej. kill, y en una version mas completa se
    // manejaria con un signal handler para limpiar shm/semaforo/FIFO.)

    return 0;
}
