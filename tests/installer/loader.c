/* An ELF loader for the installer's test: reads a payload the way elfldr's
 * elfldr_read does (up to the end of its section headers), then runs argv[1]
 * with the connection as its standard input.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <arpa/inet.h>
#include <elf.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
int main(int argc, char **argv)
{
    const int s = socket(AF_INET, SOCK_STREAM, 0), on = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(9021), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    if (argc < 3 || bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 1))
        return 1;
    const int f = accept(s, NULL, NULL);
    Elf64_Ehdr h;
    if (recv(f, &h, sizeof h, MSG_WAITALL) != sizeof h)
        return 1;
    const size_t rest = h.e_shoff + h.e_shnum * sizeof(Elf64_Shdr) - sizeof h;
    char *b = malloc(rest);
    if (recv(f, b, rest, MSG_WAITALL) != (ssize_t)rest)
        return 1;
    printf("loader: %zu bytes\n", rest + sizeof h);
    fflush(stdout);
    if (!fork())
    {
        dup2(f, 0);
        execl(argv[1], argv[1], argv[2], (char *)NULL);
    }
    close(f);
    int code = 1;
    wait(&code);
    return code != 0;
}
