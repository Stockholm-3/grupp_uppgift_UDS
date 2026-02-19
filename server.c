#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define SOCKET_PATH "/tmp/msg_server.sock"
#define MAX_MSG_LEN 256
#define MAX_MESSAGES 100
#define MAX_CLIENTS 10

typedef struct {
    char messages[MAX_MESSAGES][MAX_MSG_LEN];
    int count;            // Antal meddelanden i listan
    int next_index;       // Nästa position att skriva till (cirkulär)
    pthread_mutex_t lock; // Mutex för trådsäkerhet
} MessageList;

typedef enum { LOG_INFO, LOG_WARNING, LOG_ERROR } LogLevel;

typedef struct {
    LogLevel level;
    time_t timestamp;
    char message[MAX_MSG_LEN];
} LogEntry;

const char *level_names[] = {"INFO", "WARNING", "ERROR"};
void send_log(LogLevel level, const char *msg);

MessageList msg_list = {
    .count = 0, .next_index = 0, .lock = PTHREAD_MUTEX_INITIALIZER};

void add_message(const char *msg) {
    pthread_mutex_lock(&msg_list.lock);
    strncpy(msg_list.messages[msg_list.next_index], msg, MAX_MSG_LEN - 1);
    msg_list.messages[msg_list.next_index][MAX_MSG_LEN - 1] = '\0';

    msg_list.next_index = (msg_list.next_index + 1) % MAX_MESSAGES;

    if (msg_list.count < MAX_MESSAGES) {
        msg_list.count++;
    }

    pthread_mutex_unlock(&msg_list.lock);
}
// TODO: Implementera get_latest_message()
// Ska låsa mutex, kopiera det senaste meddelandet till buf,
// sedan låsa upp mutex. Returnera 0 vid lyckad hämtning,
// -1 om listan är tom.
int get_latest_message(char *buf, int buf_size) {
    if (buf == NULL || buf_size <= 0) {
        return -1;
    }
    pthread_mutex_lock(&msg_list.lock);

    if (msg_list.count == 0) {
        pthread_mutex_unlock(&msg_list.lock);
        return -1;
    }

    int latest_index = msg_list.next_index - 1;
    if (latest_index < 0)
        latest_index += MAX_MESSAGES;

    strncpy(buf, msg_list.messages[latest_index], buf_size - 1);
    buf[buf_size - 1] = '\0';

    pthread_mutex_unlock(&msg_list.lock);
    return 0;
}

typedef struct {
    int client_fd; // Klientens socket-filbeskrivare
    int client_id; // Unikt klient-ID
} ClientArgs;

void *client_handler(void *arg) {
    ClientArgs *args = (ClientArgs *)arg;
    char buf[MAX_MSG_LEN];
    char log_msg[512];

    snprintf(log_msg, sizeof(log_msg), "Klient %d ansluten", args->client_id);
    send_log(LOG_INFO,log_msg);
    // Steg 1: Ta emot meddelande från klienten med recv()
    ssize_t bytes_read = recv(args->client_fd, buf, sizeof(buf) - 1, 0);
    if (bytes_read <= 0) {
        snprintf(log_msg, sizeof(log_msg),
                 "Klient %d disconnected or recv error", args->client_id);
        send_log(LOG_WARNING, log_msg);
        close(args->client_fd);
        free(args);
        return NULL;
    }
    buf[bytes_read] = '\0';
    add_message(buf);

    snprintf(log_msg, sizeof(log_msg), "Klient %d sent %s", args->client_id,
             buf);
    send_log(LOG_INFO, log_msg);

    char reply[MAX_MSG_LEN];
    if (get_latest_message(reply, sizeof(reply)) == 0) {
        send(args->client_fd, reply, strlen(reply), 0);
    }

    // Steg 2: Om vi fick data - lägg till i meddelandelistan
    // med add_message()
    // Steg 3: Logga meddelandet med send_log()
    // Steg 4: Hämta senaste meddelandet och skicka tillbaka
    // till klienten med send()
    // Steg 5: Stäng klientens socket och frigör minne
    close(args->client_fd);
    free(args);
    return NULL;
}

// Global: skrivände av pipe till loggprocessen
int log_pipe_fd = -1;

// Hjälpfunktion: skicka loggmeddelande via pipe
void send_log(LogLevel level, const char *msg) {
    printf("[%s] %s\n", level_names[level], msg);
    if (log_pipe_fd < 0)
        return;

    LogEntry entry;
    entry.level = level;
    entry.timestamp = time(NULL);
    strncpy(entry.message, msg, MAX_MSG_LEN - 1);
    entry.message[MAX_MSG_LEN - 1] = '\0';

    write(log_pipe_fd, &entry, sizeof(LogEntry));
}

// TODO: Implementera log_process() som körs i barnprocessen
void log_process(int read_fd) {
    FILE *log_file = fopen("server.log", "a");
    if (!log_file) {
        perror("fopen server.log");
        exit(EXIT_FAILURE);
    }

    int stats[3] = {0, 0, 0};

    LogEntry entry;
    while (read(read_fd, &entry, sizeof(LogEntry)) == sizeof(LogEntry)) {
        struct tm *t = localtime(&entry.timestamp);
        char time_str[16];
        strftime(time_str, sizeof(time_str), "%H:%M:%S", t);

        int lvl = (entry.level >= LOG_INFO && entry.level <= LOG_ERROR)
                      ? entry.level
                      : LOG_INFO;

        fprintf(log_file, "[%s] [%s] %s\n", time_str, level_names[lvl],
                entry.message);
        stats[lvl]++;

        fflush(log_file);
    }
    fprintf(log_file, "\n Loggs result\n");
    fprintf(log_file, "INFO: %d, WARNING: %d, ERROR: %d\n", stats[LOG_INFO],
            stats[LOG_WARNING], stats[LOG_ERROR]);
    fprintf(log_file, "Totalt: %d meddelanden\n",
            stats[0] + stats[1] + stats[2]);

    fclose(log_file);
    close(read_fd);
    exit(EXIT_SUCCESS);
}

int main() {
    int pipe_fds[2];

    if (pipe(pipe_fds) == -1) {
        perror("pipe");
        exit(EXIT_FAILURE);
    }
    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        exit(EXIT_FAILURE);
    }
    if (pid == 0) {
        close(pipe_fds[1]);
        log_process(pipe_fds[0]);

    } else {
        close(pipe_fds[0]);
        log_pipe_fd = pipe_fds[1];
    }

    send_log(LOG_INFO, "Servern startar");
    // Steg 1b fortsätter härifrån...
    unlink(SOCKET_PATH);

    int server_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("socket");
        exit(EXIT_FAILURE);
    }

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, SOCKET_PATH, sizeof(addr.sun_path) - 1);

    if (bind(server_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        exit(EXIT_FAILURE);
    }

    if (listen(server_fd, MAX_CLIENTS) < 0) {
        perror("listen");
        exit(EXIT_FAILURE);
    }
    send_log(LOG_INFO, "listening on socket");

    int client_count = 0;
    while (1) {
        int client_fd = accept(server_fd, NULL, NULL);
        if (client_fd < 0) {
            perror("accept");
            continue;
        }
        // Allokera argument på heapen (tråden frigör)
        if (client_count >= MAX_CLIENTS - 1)
            send_log(LOG_WARNING, "Maxantal klienter nått");

        ClientArgs *args = malloc(sizeof(ClientArgs));
        if (!args) {
            perror("malloc");
            close(client_fd);
            continue;
        }
        args->client_fd = client_fd;
        args->client_id = ++client_count;

        pthread_t tid;
        if (pthread_create(&tid, NULL, client_handler, args) != 0) {
            send_log(LOG_ERROR, "Kunde inte skapa tråd");
            close(client_fd);
            free(args);
            continue;
        }
        pthread_detach(tid); // Vi behöver inte joina
    }

    return 0;
}