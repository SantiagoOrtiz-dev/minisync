// scan.c - Escaner recursivo de directorios
// Uso: ./scan <directorio>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <time.h>

#define MAX_ARCHIVOS 1024
#define MAX_RUTA 4096

// Estructura para guardar la metadata de cada archivo encontrado
typedef struct {
    char ruta[MAX_RUTA];
    ino_t inodo;
    off_t tamano;
    mode_t permisos;
    time_t mtime;
} InfoArchivo;

InfoArchivo lista[MAX_ARCHIVOS];
int contador = 0;

// Convierte el modo (permisos) a una cadena tipo "-rw-r--r--"
void modoAString(mode_t modo, char *out) {
    out[0] = S_ISDIR(modo) ? 'd' : (S_ISLNK(modo) ? 'l' : '-');
    out[1] = (modo & S_IRUSR) ? 'r' : '-';
    out[2] = (modo & S_IWUSR) ? 'w' : '-';
    out[3] = (modo & S_IXUSR) ? 'x' : '-';
    out[4] = (modo & S_IRGRP) ? 'r' : '-';
    out[5] = (modo & S_IWGRP) ? 'w' : '-';
    out[6] = (modo & S_IXGRP) ? 'x' : '-';
    out[7] = (modo & S_IROTH) ? 'r' : '-';
    out[8] = (modo & S_IWOTH) ? 'w' : '-';
    out[9] = (modo & S_IXOTH) ? 'x' : '-';
    out[10] = '\0';
}

// Recorre recursivamente el directorio 'ruta'
void escanearDirectorio(const char *ruta) {
    DIR *dir = opendir(ruta);
    if (dir == NULL) {
        perror(ruta);
        return;
    }

    struct dirent *entrada;
    while ((entrada = readdir(dir)) != NULL) {
        // Ignoramos "." (esta carpeta) y ".." (carpeta padre)
        if (strcmp(entrada->d_name, ".") == 0 || strcmp(entrada->d_name, "..") == 0) {
            continue;
        }

        char rutaCompleta[MAX_RUTA];
        snprintf(rutaCompleta, sizeof(rutaCompleta), "%s/%s", ruta, entrada->d_name);

        struct stat info;
        // lstat() NO sigue enlaces simbolicos: reporta el enlace mismo, no su destino.
        // Esto evita bucles infinitos si un enlace simbolico apunta a su propio padre.
        if (lstat(rutaCompleta, &info) == -1) {
            perror(rutaCompleta);
            continue;
        }

        if (S_ISLNK(info.st_mode)) {
            // Es un enlace simbolico: usamos stat() para verificar si el destino existe
            struct stat destino;
            if (stat(rutaCompleta, &destino) == -1) {
                printf("Aviso: enlace simbolico roto -> %s\n", rutaCompleta);
            }
        }

        if (S_ISDIR(info.st_mode)) {
            // Es un directorio real (no un enlace a uno): recursion
            escanearDirectorio(rutaCompleta);
        } else {
            // Es un archivo (o enlace simbolico): lo guardamos en memoria
            if (contador < MAX_ARCHIVOS) {
		snprintf(lista[contador].ruta, MAX_RUTA, "%s", rutaCompleta);
                lista[contador].inodo = info.st_ino;
                lista[contador].tamano = info.st_size;
                lista[contador].permisos = info.st_mode;
                lista[contador].mtime = info.st_mtime;
                contador++;
            } else {
                fprintf(stderr, "Advertencia: limite de %d archivos alcanzado\n", MAX_ARCHIVOS);
            }
        }
    }

    closedir(dir);
}

int main(int argc, char *argv[]) {
    if (argc != 2) {
        fprintf(stderr, "Uso: %s <directorio>\n", argv[0]);
        return 1;
    }

    escanearDirectorio(argv[1]);

    printf("\n%-35s %-8s %-10s %-11s %s\n", "ARCHIVO", "INODO", "TAMANO", "PERMISOS", "MODIFICADO");
    printf("--------------------------------------------------------------------------------\n");

    for (int i = 0; i < contador; i++) {
        char permStr[11];
        modoAString(lista[i].permisos, permStr);

        char fechaStr[32];
        struct tm *tm_info = localtime(&lista[i].mtime);
        strftime(fechaStr, sizeof(fechaStr), "%Y-%m-%d %H:%M", tm_info);

        printf("%-35s %-8lu %-10ld %-11s %s\n",
               lista[i].ruta,
               (unsigned long)lista[i].inodo,
               (long)lista[i].tamano,
               permStr,
               fechaStr);
    }

    printf("--------------------------------------------------------------------------------\n");
    printf("Total de archivos encontrados: %d\n", contador);

    return 0;
}
