# Mini Sistema de Sincronizacion de Archivos

Servicio de sincronizacion en la nube simplificado (similar a Dropbox/rsync),
implementado en C sobre Linux. Monitorea un directorio, detecta cambios
en los archivos y los sincroniza con un directorio de backup usando varios
procesos que cooperan entre si.

## Arquitectura

- **Monitor**: escanea el directorio origen cada 5 segundos, detecta archivos
  nuevos o modificados (comparando mtime y tamano) y reparte el trabajo.
- **Workers**: creados con `fork()` por el Monitor. Cada uno recibe tareas de
  copia via pipe y ejecuta `copiarArchivo()` usando solo `open()`/`read()`/`write()`.
- **Logger**: proceso independiente que recibe mensajes de los Workers via
  una FIFO con nombre (`mkfifo`) y los escribe con fecha/hora en `sync.log`.
- **Estadisticas compartidas**: memoria compartida POSIX (`shm_open`/`mmap`)
  protegida por un semaforo (`sem_open`/`sem_wait`/`sem_post`) para evitar
  condiciones de carrera entre Workers.

## Compilacion

```bash
make
```

Genera `src/scan` y `src/monitor`.

## Uso

### Scanner (comando standalone)

```bash
./src/scan <directorio>
```

Lista recursivamente los archivos con inodo, tamano, permisos y fecha de
modificacion.

### Monitor (modo interactivo)

```bash
./src/monitor <directorio_origen> <directorio_backup>
```

Corre en primer plano, imprimiendo estadisticas en cada ciclo. Detener con
Ctrl+C.

### Monitor (modo daemon)

```bash
./src/monitor <directorio_origen> <directorio_backup> --daemon
```

Corre en segundo plano. Verificar con `ps aux | grep monitor`, detener con
`pkill monitor`.

## Logs

Los eventos se registran en `sync.log`, con formato:
```
[fecha-hora] copiado archivo.txt (N bytes) [worker N]
```

## Limpieza

```bash
make clean
```

## Autor

Santiago Xavier Ortiz Garcia - Proyecto individual, Lab 2.
