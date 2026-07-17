// copiar.c - Funcion de copia de archivos usando E/S de bajo nivel
// Uso: ./copiar <origen> <destino>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <errno.h>

#define TAMANO_BUFFER 4096  // Coincide con el IO Block tipico de Linux

// Copia un archivo de 'origen' a 'destino' usando solo open/read/write.
// Devuelve 0 si tuvo exito, -1 si hubo error.
int copiarArchivo(const char *origen, const char *destino) {
    int fdOrigen, fdDestino;
    char buffer[TAMANO_BUFFER];
    ssize_t bytesLeidos, bytesEscritos;

    // Abrimos el archivo origen SOLO LECTURA
    fdOrigen = open(origen, O_RDONLY);
    if (fdOrigen == -1) {
        fprintf(stderr, "Error abriendo origen %s: %s\n", origen, strerror(errno));
        return -1;
    }

    // Necesitamos los permisos originales para replicarlos en el destino
    struct stat infoOrigen;
    if (fstat(fdOrigen, &infoOrigen) == -1) {
        fprintf(stderr, "Error en fstat de %s: %s\n", origen, strerror(errno));
        close(fdOrigen);
        return -1;
    }

    // Abrimos (o creamos) el destino: escritura, truncando si ya existia
    fdDestino = open(destino, O_WRONLY | O_CREAT | O_TRUNC, infoOrigen.st_mode);
    if (fdDestino == -1) {
        fprintf(stderr, "Error abriendo destino %s: %s\n", destino, strerror(errno));
        close(fdOrigen);
        return -1;
    }

    // Bucle de copia: leemos un bloque, escribimos ese mismo bloque, repetimos
    while ((bytesLeidos = read(fdOrigen, buffer, TAMANO_BUFFER)) > 0) {
        bytesEscritos = write(fdDestino, buffer, bytesLeidos);
        if (bytesEscritos != bytesLeidos) {
            fprintf(stderr, "Error escribiendo en %s: %s\n", destino, strerror(errno));
            close(fdOrigen);
            close(fdDestino);
            return -1;
        }
    }

    if (bytesLeidos == -1) {
        fprintf(stderr, "Error leyendo %s: %s\n", origen, strerror(errno));
        close(fdOrigen);
        close(fdDestino);
        return -1;
    }

    // fsync asegura que los datos lleguen fisicamente al disco antes de continuar
    fsync(fdDestino);

    close(fdOrigen);
    close(fdDestino);

    return 0;
}

int main(int argc, char *argv[]) {
    if (argc != 3) {
        fprintf(stderr, "Uso: %s <origen> <destino>\n", argv[0]);
        return 1;
    }

    if (copiarArchivo(argv[1], argv[2]) == 0) {
        printf("Copiado exitosamente: %s -> %s\n", argv[1], argv[2]);
    } else {
        printf("Fallo la copia de %s\n", argv[1]);
        return 1;
    }

    return 0;
}
