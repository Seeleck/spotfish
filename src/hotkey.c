/*
 * spotfish-hotkey: escucha Win+Space globalmente y activa SpotFish vía D-Bus.
 *
 * Compilar: gcc -o spotfish-hotkey spotfish-hotkey.c
 * Ejecutar como residente al inicio. Requiere estar en el grupo 'input'
 * o tener permisos de lectura en /dev/input/event*.
 */
#include <linux/input.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include <stdlib.h>
#include <sys/select.h>
#include <errno.h>
#include <sys/ioctl.h>

static int keyboard_fd = -1;
static int win_pressed = 0;

static void spotlight_toggle(void)
{
    /* Usar dbus-send para evitar depender de libdbus-1-dev */
    system("dbus-send --session --dest=org.cutefish.Spotlight /Spotlight org.cutefish.Spotlight.Toggle >/dev/null 2>&1 &");
}

static void process_key(int code, int value)
{
    if (code == KEY_LEFTMETA || code == KEY_RIGHTMETA) {
        win_pressed = (value == 1);  // key down
    } else if (code == KEY_SPACE && value == 1) {
        if (win_pressed)
            spotlight_toggle();
    }
}

static int find_keyboard(void)
{
    DIR* dir = opendir("/dev/input");
    if (!dir) return -1;
    struct dirent* ent;
    while ((ent = readdir(dir)) != NULL) {
        if (strncmp(ent->d_name, "event", 5) != 0)
            continue;
        char path[256];
        snprintf(path, sizeof(path), "/dev/input/%s", ent->d_name);
        int fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;
        unsigned long keybit[EV_MAX / 8 + 1] = {0};
        if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keybit)), keybit) < 0) {
            close(fd);
            continue;
        }
        int has_space = 0, has_meta = 0;
        for (int i = 0; i < sizeof(keybit) / sizeof(unsigned long); i++) {
            /* KEY_SPACE = 57, KEY_LEFTMETA = 125, KEY_RIGHTMETA = 126 */
            if (keybit[i / 64] & (1UL << (i % 64))) {
                if (i == 57) has_space = 1;
                if (i == 125 || i == 126) has_meta = 1;
            }
        }
        if (has_space && has_meta) {
            closedir(dir);
            return fd;
        }
        close(fd);
    }
    closedir(dir);
    return -1;
}

int main(void)
{
    keyboard_fd = find_keyboard();
    if (keyboard_fd < 0) {
        fprintf(stderr, "No se encontró dispositivo de teclado\n");
        return 1;
    }

    /* Capturar el teclado exclusivamente */
    if (ioctl(keyboard_fd, EVIOCGRAB, 1) < 0) {
        fprintf(stderr, "No se pudo capturar el teclado (¿estás en el grupo 'input'?)\n");
        close(keyboard_fd);
        return 1;
    }

    fprintf(stderr, "spotfish-hotkey: escuchando Win+Space...\n");

    struct input_event ev;
    while (1) {
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(keyboard_fd, &fds);
        struct timeval tv = { .tv_sec = 1, .tv_usec = 0 };
        int r = select(keyboard_fd + 1, &fds, NULL, NULL, &tv);
        if (r < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (r == 0) continue;
        if (!FD_ISSET(keyboard_fd, &fds)) continue;

        while (read(keyboard_fd, &ev, sizeof(ev)) == sizeof(ev)) {
            if (ev.type == EV_KEY)
                process_key(ev.code, ev.value);
        }
    }

    ioctl(keyboard_fd, EVIOCGRAB, 0);
    close(keyboard_fd);
    return 0;
}
