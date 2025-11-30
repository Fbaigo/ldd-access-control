/**
 * @mainpage Access control server module
 * @author Federico Baigorria
 * @date 18/11/12
 * @version 0.1
 * 
 * @section Intro
 * 
*/

/**
 * @file server.c
 * @brief server module implementation
 *
*/

///! For compiling
///! gcc main.c server/src/server.c server/src/ini_parser.c server/src/data_mgmt.c tiny_http_parser/src/u_http_parser.c -o main -I server/inc/ -I tiny_http_parser/inc/ -I driver/

#include "bb_modtypes.h"
#include "u_http_parser.h"
#include "server.h"

enum sv_queue_msg_types { REQUESTS_TO_SERVER=1, REPLY_TO_HTTPCLIENT, REPLY_TO_MONITOR, REPLY_TO_REGISTRY, UNSUPPORTED};
enum sv_suported_methods_type {POST=0, GET, TOTAL_METHODS};
enum sv_suported_apis_type {ADD=0, DEL, TOTAL_APIS};

/**
 * @brief HTTP supported methods (case sensitive)
 * 
 */
const char sv_supported_methods_str[TOTAL_METHODS][20] = {
    "POST", 
    "GET"
};

/**
 * @brief Supported API nodes (case sensitive)
 * @details Supporting the following nodes:
 * /agregar : Aggregate a valid code to the CodesNode linked list (allowed entry codes)
 * /eliminar : Remove a code to the CodesNode linked list (allowed entry codes)
*/
const char sv_supported_api_str[TOTAL_APIS][20] = {
    "/agregar",
    "/eliminar"
};

///! This signal flags are used by the different tasks and
///! per each forked process these will be false unless it's previously
///! changed to true
static volatile bool sig_child_rcv = false;
static volatile bool sig_int_rcv = false;
static volatile bool sig_term_rcv = false;

/* Server utils */

static void toggle_sigchld(int how) {
    ///! See https://jhucsf.github.io/spring2024/lectures/lecture32-public.pdf
    sigset_t sigs;
    sigemptyset(&sigs);
    sigaddset(&sigs, SIGCHLD);
    sigprocmask(how, &sigs, NULL);
}

static void toggle_sigint(int how) {
    sigset_t sigs;
    sigemptyset(&sigs);
    sigaddset(&sigs, SIGINT);
    sigprocmask(how, &sigs, NULL);
}

/** @defgroup ServerUtils Server utils
 *  List here some of the functions
 *  @{
 */

/**
 * @fn static int32_t nod(uint32_t n)
 * @brief Return the number of digits of a given number
 * @details Used for computing how many ASCII characters may take a number n
 * @param n : input number
 * @return number of digits 
 */
static int32_t nod(uint32_t n) {
    /*
        I liked this approach, simple and raw speed. No need for fancy algos
        I didn't want to make my own algoritmic number of digits function
        https://stackoverflow.com/questions/1068849/how-do-i-determine-the-number-of-digits-of-an-integer-in-c
    */
    if (n < 0) return -1;
    if (n < 10) return 1;
    if (n < 100) return 2;
    if (n < 1000) return 3;
    if (n < 10000) return 4;
    if (n < 100000) return 5;
    if (n < 1000000) return 6;
    if (n < 10000000) return 7;
    if (n < 100000000) return 8;
    if (n < 1000000000) return 9;
    /*      2147483647 is 2^31-1 - add more ifs as needed
       and adjust this final return as well. */
    return 10;
}

static void client_logging(const char* level, const char *format, ...) {
    va_list args;
    va_start(args, format);
    fprintf(stdout, "[CLIENT] %s: ", level);
    vfprintf(stdout, format, args);
    va_end(args);
}

static void server_logging(const char* level, const char *format, ...) {
    va_list args;
    va_start(args, format);
    fprintf(stdout, "[SERVER] %s: ", level);
    vfprintf(stdout, format, args);
    va_end(args);
}

/** @} */ // end of ServerUtils

/* Signals */
static void sv_sigint_handler(int signum){
    toggle_sigint(SIG_BLOCK);
    sig_int_rcv = true;
    toggle_sigint(SIG_UNBLOCK);
}

static void sv_sigterm_handler(int signum){
    toggle_sigint(SIG_BLOCK);
    sig_term_rcv = true;
    toggle_sigint(SIG_UNBLOCK);
}

static void sv_sigchild_handler(int sig){
    int status;
    pid_t pid;

    while ((pid = waitpid(-1, &status, WNOHANG)) > 0) {
        toggle_sigchld(SIG_BLOCK);
        sig_child_rcv = true;
        toggle_sigchld(SIG_UNBLOCK);
    }
}

/* HTML - HTTP methods*/
static char* sv_format_http_response(size_t body_len, char* body){                                
    char* http_buffer = NULL;
    const char http_header[] = "HTTP/1.1 200 OK\r\n";
    const char http_type[] = "Content-Type: text/html; charset=utf-8\r\n";
    const char http_content_len[] = "Content-Length: ";

    ///! If using keep alive
    //const char http_keepalive[] = "Keep-Alive: timeout=600, max=100\r\n\r\n";
    //const char http_connection[] = "Connection: keep-alive\r\n";

    ///! If not using keep alive
    const char http_connection[] = "Connection: close\r\n\r\n";
    //const char http_connection[] = "Connection: keep-alive\r\n\r\n";

    const char http_rn[] = "\r\n";

    uint32_t body_len_nod = nod(body_len);
    uint32_t http_total_len;

    /*http_total_len = sizeof(http_header) + sizeof(http_content_len)
    + body_len_nod + sizeof(http_rn) + sizeof(http_type) 
    + sizeof(http_connection) + sizeof(http_keepalive) + body_len;

    http_buffer = (char*) malloc(sizeof(char) * http_total_len);
    if(http_buffer == NULL){
        client_logging(ERROR_LVL, "Failed to dynamically allocate the HTTP response\n");
    }
    else {
        sprintf(http_buffer, 
        "%s"
        "%s%lu%s"
        "%s"
        "%s%s%s",
        http_header, http_content_len, body_len, 
        http_rn, http_type, http_connection, http_keepalive, body);
    }*/

    http_total_len = sizeof(http_header) + sizeof(http_content_len)
        + body_len_nod + sizeof(http_rn) + sizeof(http_type) 
        + sizeof(http_connection) + body_len +1;

    http_buffer = (char*) malloc(sizeof(char) * http_total_len);
    if(http_buffer == NULL){
        client_logging(ERROR_LVL, "Failed to dynamically allocate the HTTP response\n");
    }
    else {
        sprintf(http_buffer, 
        "%s"
        "%s%u%s"
        "%s"
        "%s%s",
        http_header, http_content_len, body_len, 
        http_rn, http_type, http_connection, body);
    }
    
    return http_buffer;
}

static char* sv_update_html_valid_entries(MyLocalServer *server, uint32_t *final_size){
    struct ClientQueueMsg new_msg_queue;
    int err;
    ssize_t bytes;

    const char header_codes[] = "<h1>Códigos</h1>";
    const char table_start[] = "<table><tr><th>Válidos</th></tr>";
    const char table_end[] = "</table>";

    const char table_entry_start[] = "<tr><td>";
    const char table_entry_end[] = "</td></tr>";

    char code_str[4];

    uint32_t html_codes_table_size, html_codes_header_size, table_cnt=0;
    int32_t code =-1;
    html_codes_header_size = sizeof(header_codes) + 
        sizeof(table_start);

    char *html_table_entry = NULL, *html_table_entry_temp = NULL;

    ///! Example of table entry: <tr><td>5611</td></tr>
    html_table_entry = (char*) malloc(sizeof(char) * html_codes_header_size);

    if(html_table_entry == NULL){
        client_logging(INFO_LVL, "Failed to dynamically allocate the table's header\n");
        return html_table_entry;
    }

    strcpy(html_table_entry, header_codes);
    strcat(html_table_entry, table_start);

    memset(&new_msg_queue, 0, sizeof(ClientQueueMsg));

    new_msg_queue.mtype = REQUESTS_TO_SERVER;
    new_msg_queue.mtext.action = PEEK_CODE;
    new_msg_queue.mtext.newcode = -1;

    err = msgsnd(server->msgq, &new_msg_queue, sizeof(new_msg_queue.mtext), 0);
    if(err < 0){
        client_logging(INFO_LVL, "Failed to request codes table from server\n");
        return html_table_entry;
    }

    do{
        bytes = msgrcv(server->msgq, &new_msg_queue, sizeof(new_msg_queue.mtext), REPLY_TO_HTTPCLIENT, 0);
        if(bytes <= 0){
            client_logging(INFO_LVL, "Received empty response from server. No available code\n");
            break;
        }

        code = new_msg_queue.mtext.newcode;

        if(code >= 0){
            html_codes_table_size = sizeof(table_entry_start) +
            sizeof(table_entry_end) + APP_CODES_LEN;

            table_cnt++;

            html_table_entry_temp = (char *)realloc(html_table_entry, (table_cnt * sizeof(char) * html_codes_table_size) + html_codes_header_size);

            if(html_table_entry_temp == NULL){
                free(html_table_entry);
                client_logging(INFO_LVL, "Failed to dynamically create first table entry\n");
                html_table_entry = NULL;
                break;
            }
            else {
                html_table_entry = html_table_entry_temp;

                strcat(html_table_entry, table_entry_start);
                sprintf(code_str, "%d", code);
                strcat(html_table_entry, code_str);
                strcat(html_table_entry, table_entry_end);
            }
        }
    }while(code >= 0);

    html_table_entry_temp = (char *)realloc(html_table_entry, (table_cnt * sizeof(char) * html_codes_table_size) + html_codes_header_size + sizeof(table_end));
    if(html_table_entry_temp == NULL){
        free(html_table_entry);
        client_logging(INFO_LVL, "Failed to dynamically complete the table\n");
        html_table_entry = NULL;
    }
    else {
        html_table_entry = html_table_entry_temp;
        strcat(html_table_entry, table_end);
        *final_size = (table_cnt * sizeof(char) * html_codes_table_size) + html_codes_header_size + sizeof(table_end);
    }

    return html_table_entry;
}

static char* sv_update_html_log_entries(MyLocalServer *server, uint32_t *final_size){
    struct ClientQueueMsg new_msg_queue;
    int err;
    ssize_t bytes;

    const char header_logs[] = "<h1>Log</h1>";
    const char table_style[] = "<table style=\"width:400px;border: 1px solid;\">";
    const char table_columns[] = 
        "<tr>"
        "<th>Fecha</th>"
        "<th>Hora</th>"
        "<th>Código</th>"
        "<th>Estado</th>"
        "</tr>";
    const char table_end[] = "</table>";
    const char cell_entry_start[] = "<td>";
    const char cell_entry_end[] = "</td>";
    const char row_entry_start[] = "<tr>";
    const char row_entry_end[] = "</tr>";

    //char log_date[APP_DATE_LEN], log_time[APP_TIME_LEN], log_code[APP_CODES_LEN], log_status[APP_CODE_STATUS];

    const uint32_t cells_qty = 4; ///! Date, Time, Code, <Valid/Invalid>

    uint32_t html_logs_table_size, html_logs_header_size, table_cnt=0;
    struct ActivityEntry info;
    html_logs_header_size = sizeof(header_logs) + 
        sizeof(table_style) + sizeof(table_columns);

    char *html_table_entry = NULL, *html_table_entry_temp = NULL;

    ///! Example of table entry: <tr><td>02/08/2025</td><td>12:45:22</td><td>5611</td><td>Válido</td></tr>
    html_table_entry = (char*) malloc(sizeof(char) * html_logs_header_size);

    if(html_table_entry == NULL){
        client_logging(INFO_LVL, "Failed to dynamically allocate the table's header\n");
        return html_table_entry;
    }

    strcpy(html_table_entry, header_logs);
    strcat(html_table_entry, table_style);
    strcat(html_table_entry, table_columns);

    memset(&new_msg_queue, 0, sizeof(ClientQueueMsg));
    memset(&info, 0, sizeof(ActivityEntry));

    new_msg_queue.mtype = REQUESTS_TO_SERVER;
    new_msg_queue.mtext.action = PEEK_LOG;

    err = msgsnd(server->msgq, &new_msg_queue, sizeof(new_msg_queue.mtext), 0);
    if(err < 0){
        client_logging(INFO_LVL, "Failed to request logs table from server\n");
        return html_table_entry;
    }

    do {
        bytes = msgrcv(server->msgq, &new_msg_queue, sizeof(new_msg_queue.mtext), REPLY_TO_HTTPCLIENT, 0);
        if(bytes <= 0){
            client_logging(INFO_LVL, "Received empty response from server. No available code\n");
            break;
        }

        info = new_msg_queue.mtext.newactivity;

        if(info.logtime != NULL){
            html_logs_table_size = sizeof(row_entry_start) +
            sizeof(row_entry_end) + cells_qty * (sizeof(cell_entry_start) + sizeof(cell_entry_end));

            html_logs_table_size += APP_DATE_LEN + APP_TIME_LEN + APP_CODE_STATUS;
            table_cnt++;

            html_table_entry_temp = (char *)realloc(html_table_entry, (table_cnt * sizeof(char) * html_logs_table_size) + html_logs_header_size);

            if(html_table_entry_temp == NULL){
                free(html_table_entry);
                client_logging(INFO_LVL, "Failed to dynamically create first table entry\n");
                html_table_entry = NULL;
                break;
            }
            else {
                html_table_entry = html_table_entry_temp;

                strcat(html_table_entry, row_entry_start);

                strcat(html_table_entry, cell_entry_start);
                strcat(html_table_entry, info.log_date);
                strcat(html_table_entry, cell_entry_end);

                strcat(html_table_entry, cell_entry_start);
                strcat(html_table_entry, info.log_time);
                strcat(html_table_entry, cell_entry_end);

                strcat(html_table_entry, cell_entry_start);
                strcat(html_table_entry, info.log_code);
                strcat(html_table_entry, cell_entry_end);

                strcat(html_table_entry, cell_entry_start);
                strcat(html_table_entry, info.code_status);
                strcat(html_table_entry, cell_entry_end);

                strcat(html_table_entry, row_entry_end);
            }
        }
    }while(info.logtime != NULL);

    html_table_entry_temp = (char *)realloc(html_table_entry, (table_cnt * sizeof(char) * html_logs_table_size) + html_logs_header_size + sizeof(table_end));
    if(html_table_entry_temp == NULL){
        free(html_table_entry);
        client_logging(INFO_LVL, "Failed to dynamically complete the table\n");
        html_table_entry = NULL;
    }
    else {
        html_table_entry = html_table_entry_temp;
        strcat(html_table_entry, table_end);
        *final_size = (table_cnt * sizeof(char) * html_logs_table_size) + html_logs_header_size + sizeof(table_end);
    }

    return html_table_entry;

}

/* App task */
static int client_app(MyLocalServer *server, char* buffer){
    struct ClientQueueMsg new_msg_queue;

    http_content http_request;
    uint32_t html_total_size, html_valid_codes_size, html_logs_size;
    char *html_valid_entries_table=NULL, *html_log_entries_table=NULL;
    char *dynamic_html_site=NULL, *http_response=NULL;
    char *body_data=NULL;
    int err, ret_val=0;

    parse_http_request(buffer, &http_request);

    //client_logging(DEBUG_LVL, "Method: %s\n", http_request.method);
    //client_logging(DEBUG_LVL, "Host: %s\n", http_request.host);

    /* GET method: compile the entire HTML site and send it */
    if(strcmp(http_request.method, sv_supported_methods_str[GET]) == 0){

        html_valid_entries_table = sv_update_html_valid_entries(server, &html_valid_codes_size);
        html_log_entries_table = sv_update_html_log_entries(server, &html_logs_size);

        if(html_valid_entries_table == NULL || html_log_entries_table == NULL){
            client_logging(ERROR_LVL, "Failed to compile the final HTML site: valid entries or log tables\n");
            ret_val = -1;
            return ret_val;
        }

        html_total_size = html_valid_codes_size + html_logs_size + server->html_body_size;
        dynamic_html_site = (char*) malloc(sizeof(char) * html_total_size);

        if(dynamic_html_site == NULL){
            client_logging(ERROR_LVL, "Failed to compile the final HTML site: complete HTML site\n");
        } 
        else{ 
            strcpy(dynamic_html_site, server->html_body_start);
            strcat(dynamic_html_site, html_valid_entries_table);
            strcat(dynamic_html_site, html_log_entries_table);
            strcat(dynamic_html_site, server->html_body_end);

            http_response = sv_format_http_response(html_total_size, dynamic_html_site);
            free(dynamic_html_site);
        }

        free(html_valid_entries_table);
        free(html_log_entries_table);

        if(http_response != NULL){
            send(server->cli_socket_fd, http_response, strlen(http_response), 0);
            free(http_response);
        }
        else {
            client_logging(ERROR_LVL, "Failed to compile the HTTP response\n");
        }

    }

    if(strcmp(http_request.method, sv_supported_methods_str[POST]) == 0){
        //client_logging(DEBUG_LVL, "API: %s\n", http_request.api);
        //client_logging(DEBUG_LVL, "Body: %s\n", http_request.body);

        if(strcmp(http_request.api, sv_supported_api_str[ADD]) == 0){
            (void) strtok(http_request.body, "=");
            body_data = strtok(NULL, (const char*) "=");

            new_msg_queue.mtype = REQUESTS_TO_SERVER;
            new_msg_queue.mtext.newcode = atoi(body_data);
            new_msg_queue.mtext.action = ADD_NEW_CODE;

            err = msgsnd(server->msgq, &new_msg_queue, sizeof(new_msg_queue.mtext), 0); ///! Will trigger a push_code on the server side
            if(err < 0)
                client_logging(ERROR_LVL, "Failed to request new code %d to be added into the database\n", new_msg_queue.mtext.newcode);
        }

        if(strcmp(http_request.api, sv_supported_api_str[DEL]) == 0){
            (void) strtok(http_request.body, "=");
            body_data = strtok(NULL, (const char*) "=");

            new_msg_queue.mtype = REQUESTS_TO_SERVER;
            new_msg_queue.mtext.newcode = atoi(body_data);
            new_msg_queue.mtext.action = DEL_CODE;

            err = msgsnd(server->msgq, &new_msg_queue, sizeof(new_msg_queue.mtext), 0); ///! Will trigger a push_code on the server side
            if(err < 0)
                client_logging(ERROR_LVL, "Failed to send DEL request to server\n");
        }

        http_response = sv_format_http_response(3, "\r\n");
        if(http_response != NULL){
            send(server->cli_socket_fd, http_response, strlen(http_response), 0);
            free(http_response);
        }
        else {
            client_logging(ERROR_LVL, "Failed to compile the HTTP response\n");
        }

        //ret_val = -1;
    }

    return ret_val;

}

/* Server handling */

/**
 * @fn void server_post_accept_task(MyLocalServer* server)
 * @brief Clients attendance task
 * @details
 * Resources taken:
 * - message queue msgq
 * - client socket cli_socket_fd
 * - HTML site html_body_start and html_body_end 
 * @param server: local server object 
 * @return void
 */
static void server_post_accept_task(MyLocalServer* server){
    ssize_t msg_len;
    sv_load_html_site(server);

    struct sigaction sa;
    sa.sa_handler = sv_sigint_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0; // recv is not restarted by SA_RESTART

    int graceful_end = false;

    if (sigaction(SIGINT, &sa, NULL) == -1) {
        server_logging(ERROR_LVL, "Failed to register signal SIGINT handler at server_post_accept_task\n");
        exit(EXIT_FAILURE);
    }

    while(!sig_int_rcv){
        char buffer[2048] = { 0 };
        msg_len = recv(server->cli_socket_fd, buffer, sizeof(buffer), 0);

        if(sig_int_rcv){
            break;
        }

        if(msg_len > 0){
            //client_logging(INFO_LVL, "Message from client %s\n%s\n", server->cli_addr_readable, buffer);
            client_logging(INFO_LVL, "Message from client %s\n", server->cli_addr_readable);
            
            client_app(server, buffer); ///! Not a task, servers the website
            sleep(1);   ///! This delay is on purpose. Let the browser take the reply and process it before terminating the connection
            
            free(server->html_body_end);
            free(server->html_body_start);
            close(server->cli_socket_fd);

            client_logging(INFO_LVL, "Connection terminated by server\n");
            
            graceful_end = true;
            break;
        } 
        else if (msg_len == 0) {
            client_logging(INFO_LVL, "Connection terminated by client: %s\n", server->cli_addr_readable);
            
            free(server->html_body_end);
            free(server->html_body_start);
            close(server->cli_socket_fd);

            graceful_end = true;
            break;
        } else {
            client_logging(ERROR_LVL, "Failed to receive data from client %s. Terminating\n", server->cli_addr_readable);
            
            close(server->cli_socket_fd);
            graceful_end = true;
            exit(EXIT_FAILURE);
        }
    }

    if(graceful_end == false){
        pid_t device_handler = getpid();
        client_logging(INFO_LVL, "SIGINT signal received. Stopping device registry app handler. PID: %d\n", device_handler);

        if(close(server->cli_socket_fd) < 0 ){
            exit(EXIT_FAILURE);
        }

        if(server->html_body_end != NULL){
            free(server->html_body_end);
        }
        if(server->html_body_start){
            free(server->html_body_start);
        }
    }

    exit(EXIT_SUCCESS);
}

static void app_device_registry_handler(int app_msgq, int fd){
    struct ClientQueueMsg new_msg_queue;
    struct ac_arguments commands;
    char devbuffer[2];
    ssize_t bytes;

    struct sigaction sa;
    sa.sa_handler = sv_sigint_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0; // msgrcv is not restarted by SA_RESTART

    if (sigaction(SIGINT, &sa, NULL) == -1) {
        client_logging(ERROR_LVL, "Failed to register signal SIGINT handler at app_device_registry_handler\n");
        exit(EXIT_FAILURE);
    }

    memset(&new_msg_queue, 0, sizeof(ClientQueueMsg));
    memset(devbuffer, 0, sizeof(devbuffer));

    client_logging(INFO_LVL, "Application's device registry task started\n");

    while(!sig_int_rcv){
        bytes = msgrcv(app_msgq, &new_msg_queue, sizeof(new_msg_queue.mtext), REPLY_TO_REGISTRY, 0);
        
        if(sig_int_rcv){
            break;
        }

        if(bytes <= 0){
            client_logging(INFO_LVL, "Received empty response from server. Can't proceed\n");
            continue;
        }
    
        if(fd > 0){
            commands.command = ORANGE_LED_ON;
            commands.msec = 100;
            devbuffer[0] = (char) commands.command;
            devbuffer[1] = (char) commands.msec;

            write(fd, devbuffer, sizeof(devbuffer));

            commands.command = BEEP;
            commands.msec = 10;
            devbuffer[0] = (char) commands.command;
            devbuffer[1] = (char) commands.msec;

            write(fd, devbuffer, sizeof(devbuffer));
        } 
        else {
            client_logging(ERROR_LVL, "Critical. Invalid file descriptor\n");
            close(fd);
            exit(EXIT_FAILURE);
        }
    }

    pid_t device_handler = getpid();
    client_logging(INFO_LVL, "SIGINT signal received. Stopping device registry app handler. PID: %d\n", device_handler);
    
    if(fd > 0){
        close(fd);
    }

    exit(EXIT_SUCCESS);
}
/**
 * @brief Read codes
 * 
 */
void app_monitor_task(int app_msgq){
    struct ClientQueueMsg new_msg_queue;
    ActivityEntry new_entry;
    time_t entry_rawtime;
    int err;
    ssize_t bytes;
    int fd, status;
    char devbuffer[BB_MAXCODE_LEN];
    const char* devpath = "/dev/actd3";
    struct ac_arguments commands;
    pid_t app_registry_pid, app_monitor_pid, return_pid;

    struct sigaction sa_int, sa_term;

    sa_int.sa_handler = sv_sigint_handler;
    sigemptyset(&sa_int.sa_mask);
    sa_int.sa_flags = 0; // read is not restarted by SA_RESTART

    if (sigaction(SIGINT, &sa_int, NULL) == -1) {
        server_logging(ERROR_LVL, "Failed to register signal SIGINT handler at app_monitor_task\n");
        exit(EXIT_FAILURE);
    }
    
    sa_term.sa_handler = sv_sigterm_handler;
    sigemptyset(&sa_term.sa_mask);
    sa_term.sa_flags = 0; // accept is not restarted by SA_RESTART

    if (sigaction(SIGTERM, &sa_term, NULL) == -1) {
        server_logging(ERROR_LVL, "Failed to register signal SIGTERM handler at app_monitor_task\n");
        exit(EXIT_FAILURE);
    }

    client_logging(INFO_LVL, "Opening device %s\n", devpath);
    fd = open(devpath, O_RDWR | O_CREAT, 0666); // Open for writing (must much uevent driver, requires 0666)

    if(fd < 0){
        client_logging(ERROR_LVL, "Failed to open the device\n");
        exit(EXIT_FAILURE);
    }
    
    fflush(stdout);
    app_registry_pid = fork();
    if (app_registry_pid < 0) {
        client_logging(WARN_LVL, "Can't create monitor for code registry. Not critical\n");
    } 
    else if (app_registry_pid == 0) {
        app_device_registry_handler(app_msgq, fd);
        exit(EXIT_SUCCESS);
    }

    client_logging(INFO_LVL, "Application's monitor task started\n");

    while(!sig_int_rcv){
        bytes = read(fd, devbuffer, sizeof(devbuffer));

        if(sig_int_rcv){
            break;
        }

        if (bytes < 0) {
            if (errno == EBADF) {
                client_logging(ERROR_LVL, "Stopping app monitor task. Bad file descriptor\n");
                fd = -1;
                exit(EXIT_SUCCESS);
            } 
            else {
                client_logging(ERROR_LVL, "Failed to read the device. Retrying\n");
                ///! TODO: Add tryouts
                continue;
            } 

        } 
        else if (bytes == 0) {
            continue; ///! EOF
        } 
        else {
            if(devbuffer[0] == 'F'){
                client_logging(INFO_LVL, "New activity registered. Invalid format code\n");
                memset(devbuffer, 0, sizeof(devbuffer));
                continue;
            }
            else {
                client_logging(INFO_LVL, "New activity registered. Input code: %d\n", atoi(devbuffer));
            }
        }

        ///! Valgrind spot: Syscall param msgsnd(msgp->mtext) points to uninitialised byte(s)
        memset(&new_msg_queue, 0, sizeof(ClientQueueMsg));
        memset(&new_entry, 0, sizeof(ActivityEntry));

        ///! Raw data (read operation)
        time(&entry_rawtime);
        new_entry.logtime = localtime(&entry_rawtime);
        new_entry.code = atoi(devbuffer);

        strftime(new_entry.log_date, sizeof(new_entry.log_date), "%d/%m/%Y", new_entry.logtime);
        strftime(new_entry.log_time, sizeof(new_entry.log_time), "%H:%M:%S", new_entry.logtime);
        sprintf(new_entry.log_code, "%d", new_entry.code);

        ///! Validate code
        new_msg_queue.mtype = REQUESTS_TO_SERVER;
        new_msg_queue.mtext.action = VALIDATE_CODE;
        new_msg_queue.mtext.newactivity = new_entry;

        err = msgsnd(app_msgq, &new_msg_queue, sizeof(new_msg_queue.mtext), 0);

        bytes = msgrcv(app_msgq, &new_msg_queue, sizeof(new_msg_queue.mtext), REPLY_TO_MONITOR, 0);
        if(bytes <= 0){
            client_logging(WARN_LVL, "Received empty response from server. Can't validate code\n");
            continue;
        }
        
        memset(devbuffer, 0, sizeof(devbuffer));

        if(new_msg_queue.mtext.server_reply == CODE_IS_VALID){
            strcpy(new_entry.code_status, "Válido");
            commands.command = GREEN_LED_ON;
            commands.msec = 100;
            devbuffer[0] = (char) commands.command;
            devbuffer[1] = (char) commands.msec;

            write(fd, devbuffer, 2);

            commands.command = BEEP;
            commands.msec = 10;
            devbuffer[0] = (char) commands.command;
            devbuffer[1] = (char) commands.msec;

            write(fd, devbuffer, 2);
        }
        else {
            strcpy(new_entry.code_status, "Inválido");
            commands.command = RED_LED_ON;
            commands.msec = 100;
            devbuffer[0] = (char) commands.command;
            devbuffer[1] = (char) commands.msec;

            write(fd, devbuffer, 2);

            commands.command = BEEP;
            commands.msec = 50;
            devbuffer[0] = (char) commands.command;
            devbuffer[1] = (char) commands.msec;

            write(fd, devbuffer, 2);
        }
                
        new_msg_queue.mtype = REQUESTS_TO_SERVER;
        new_msg_queue.mtext.action = ADD_NEW_ENTRY;
        new_msg_queue.mtext.newactivity = new_entry;

        err = msgsnd(app_msgq, &new_msg_queue, sizeof(new_msg_queue.mtext), 0);
        if(err < 0){
            client_logging(WARN_LVL, "Failed to send new activity record \n");
        }

    }

    app_monitor_pid = getpid();
    client_logging(INFO_LVL, "SIGINT signal received. Stopping application monitor task: PID %d\n", app_monitor_pid);

    return_pid = waitpid(app_registry_pid, &status, 0);
    if(return_pid > 0){
        server_logging(INFO_LVL, "Device registry handler task PID: %d ended \n", app_registry_pid);
    }

    if(fd != -1){
        close(fd);
        fd = -1;
        client_logging(INFO_LVL, "Device %s is closed\n", devpath);
        exit(EXIT_SUCCESS);
    }
}

/**
 * @fn void sv_listen_task(MyLocalServer *server)
 * @brief Server's listen task
 * @details Server's listen state (task). Supports only one active connection
 * (see max_active_conns). After accepting a task it will the client attendance 
 * task server_post_accept_task.
 * 
 * @warning This is the only task that must use and modify the active_conns member
 * so there's no concurrency measures.
 * @param server: local server object 
 * @return void
 */
static void sv_listen_task(MyLocalServer *server){
    char client_addr_str[16];
    char client_port_str[6];
    socklen_t len;
    struct sigaction sa_child, sa_int, sa_term;
    pid_t listener;

    sa_int.sa_handler = sv_sigint_handler;
    sigemptyset(&sa_int.sa_mask);
    sa_int.sa_flags = 0; // accept is not restarted by SA_RESTART

    if (sigaction(SIGINT, &sa_int, NULL) == -1) {
        server_logging(ERROR_LVL, "Failed to register signal SIGINT handler at sv_listen_task\n");
        exit(EXIT_FAILURE);
    }

    sa_term.sa_handler = sv_sigterm_handler;
    sigemptyset(&sa_term.sa_mask);
    sa_term.sa_flags = 0; // accept is not restarted by SA_RESTART

    if (sigaction(SIGTERM, &sa_term, NULL) == -1) {
        server_logging(ERROR_LVL, "Failed to register signal SIGTERM handler at sv_listen_task\n");
        exit(EXIT_FAILURE);
    }

    server_logging(INFO_LVL, "Server listener task started\n");

    ///! Must close the server->sv_socket_fd upon termination
    ///! server_post_accept_task has its sv_socket_fd closed
    while(!sig_int_rcv && !sig_term_rcv){
        len = sizeof(server->_cli_addr);
        server->cli_socket_fd = accept(server->sv_socket_fd, (struct sockaddr *)&server->_cli_addr, &len);
        
        if(sig_int_rcv || sig_term_rcv){
            break;
        }

        ///! Allow new connections when the children is terminated (post accept task)
        if(sig_child_rcv){
            server_logging(INFO_LVL, "SIGCHLD handler: Child process %d terminated.\n", server->cli_pid);

            sig_child_rcv = false;
            if(server->active_conns > 0)
                server->active_conns--;
            else {
                server->active_conns = 0;
            }
            
            signal(SIGCHLD, SIG_DFL);    ///! restore default handler
        }

        strncpy(client_addr_str, inet_ntoa(server->_cli_addr.sin_addr), sizeof(client_addr_str)/sizeof(char));
        snprintf(client_port_str, sizeof(client_port_str)/sizeof(char), "%hu", ntohs(server->_cli_addr.sin_port));

        if(server->cli_socket_fd < 0){
            server_logging(WARN_LVL, "Client connection failed. From: %s:%s\n", client_addr_str, client_port_str);
            continue;
        }

        if(server->active_conns >= server->max_active_conns){
            server_logging(INFO_LVL, "Maximum active connections reached. Closing connection from: %s:%s\n", client_addr_str, client_port_str);
            close(server->cli_socket_fd);
            server->cli_socket_fd = -1;
            continue;
        }

        server_logging(INFO_LVL, "Connection accepted from: %s:%s\n", client_addr_str, client_port_str);
        snprintf(server->cli_addr_readable, sizeof(server->cli_addr_readable)/sizeof(char), 
            "%s:%s", client_addr_str, client_port_str);
        
        ///! Signal registry
        sigemptyset(&sa_child.sa_mask);
        sa_child.sa_handler = sv_sigchild_handler;
        sa_child.sa_flags = SA_RESTART | SA_NOCLDSTOP;

        if (sigaction(SIGCHLD, &sa_child, NULL) < 0) {
            server_logging(ERROR_LVL, "Failed to register signal SIGCHLD handler\n");
            close(server->cli_socket_fd);
            server->cli_socket_fd = -1;
            continue;
        } else {
            server_logging(INFO_LVL, "Signal SIGCHLD handler registered\n");
        }

        fflush(stdout);
        server->cli_pid = fork();
        if (server->cli_pid < 0) {
            server_logging(WARN_LVL, "Can't create client task attendance\n");
        } 
        else if (server->cli_pid == 0) {
            close(server->sv_socket_fd);
            server_post_accept_task(server);
            exit(EXIT_SUCCESS);
        }

        server->active_conns++;
        server_logging(INFO_LVL, "Active clients: %d\n", server->active_conns);
        //server_logging(DEBUG_LVL, "File %s line no %d - Client PID: %d\n", __FILE__, __LINE__, server->cli_pid);
        close(server->cli_socket_fd);
        server->cli_socket_fd = -1;
    }

    listener = getpid();
    server_logging(INFO_LVL, "SIGINT signal received. Stopping server listener task: PID %d\n", listener);

    if(server->cli_socket_fd > 0){
        close(server->cli_socket_fd);
    }

    if(server->sv_socket_fd > 0){
        close(server->sv_socket_fd);
    }

    exit(EXIT_SUCCESS);
}

/* At this point resources:
    message queue
    CodesNode stack
    LogsNode stack
 */
static void sv_data_mgmt_task(MyLocalServer *server){
    struct ClientQueueMsg client_msg;
    ssize_t bytes;
    int32_t code;
    int err;
    CodesNode *codes_tempstack;
    LogsNode *logs_tempstack;
    ActivityEntry activity;
    bool retval;

    struct sigaction sa_int, sa_term;

    sa_int.sa_handler = sv_sigint_handler;
    sigemptyset(&sa_int.sa_mask);
    sa_int.sa_flags = 0; // msgrcv is not restarted by SA_RESTART

    if (sigaction(SIGINT, &sa_int, NULL) == -1) {
        server_logging(ERROR_LVL, "Failed to register signal SIGINT handler at sv_data_mgmt_task\n");
        exit(EXIT_FAILURE);
    }

    sa_term.sa_handler = sv_sigterm_handler;
    sigemptyset(&sa_term.sa_mask);
    sa_term.sa_flags = 0; // accept is not restarted by SA_RESTART

    if (sigaction(SIGTERM, &sa_term, NULL) == -1) {
        server_logging(ERROR_LVL, "Failed to register signal SIGTERM handler at sv_data_mgmt_task\n");
        exit(EXIT_FAILURE);
    }

    server_logging(INFO_LVL, "Server's data management task started\n");

    memset(&client_msg, 0, sizeof(ClientQueueMsg));

    while(!sig_int_rcv && !sig_term_rcv){
        bytes = msgrcv(server->msgq, &client_msg, sizeof(client_msg.mtext), REQUESTS_TO_SERVER, 0); ///! IPC_NOWAIT for nonblocking

        if(sig_int_rcv || sig_term_rcv){
            break;            
        }

        if(bytes > 0){
            if(client_msg.mtext.action == ADD_NEW_CODE){  
                server_logging(INFO_LVL, "Pushing new valid code to DB %d\n", client_msg.mtext.newcode);
                retval = validate_code(&server->codes_stack, client_msg.mtext.newcode);

                if(!retval){
                    push_code(&server->codes_stack, client_msg.mtext.newcode);

                    client_msg.mtype = REPLY_TO_REGISTRY;
                    client_msg.mtext.newcode = client_msg.mtext.newcode;
                    client_msg.mtext.action = NULL_CODE;
                    client_msg.mtext.server_reply = NULL_REPLY;

                    err = msgsnd(server->msgq, &client_msg, sizeof(client_msg.mtext), 0); ///! Maybe IPC_NOWAIT is better
                    if(err < 0)
                        break;
                }
                else {
                    server_logging(INFO_LVL, "Duplicated code %d. Already in DB\n", client_msg.mtext.newcode);
                }
            }

            if(client_msg.mtext.action == DEL_CODE){  
                server_logging(INFO_LVL, "Attempting to delete code: %d\n", client_msg.mtext.newcode);
                if( !delete_code(&server->codes_stack, client_msg.mtext.newcode) ) {
                    server_logging(INFO_LVL, "Could not delete code: %d\n", client_msg.mtext.newcode);
                } 
                else{
                    server_logging(INFO_LVL, "Code: %d deleted\n", client_msg.mtext.newcode);
                }
            }

            if(client_msg.mtext.action == PEEK_CODE){
                codes_tempstack = server->codes_stack;

                do{
                    code = peek_code(&codes_tempstack);
                    server_logging(INFO_LVL, "Retrieved code: %d\n", code); ///! -1 means empty

                    client_msg.mtype = REPLY_TO_HTTPCLIENT;
                    client_msg.mtext.newcode = code;
                    client_msg.mtext.action = NULL_CODE;
                    client_msg.mtext.server_reply = NULL_REPLY;

                    err = msgsnd(server->msgq, &client_msg, sizeof(client_msg.mtext), 0); ///! Maybe IPC_NOWAIT is better
                    if(err < 0)
                    {
                        break;
                    }
                } while(code >= 0);
            }

            if(client_msg.mtext.action == VALIDATE_CODE){
                server_logging(INFO_LVL, "Validating entry code: %d\n", client_msg.mtext.newactivity.code);

                retval = validate_code(&server->codes_stack, client_msg.mtext.newactivity.code);
                client_msg.mtype = REPLY_TO_MONITOR;
                client_msg.mtext.action = NULL_CODE;

                if(retval){
                    client_msg.mtext.server_reply = CODE_IS_VALID;
                    server_logging(INFO_LVL, "Code %d is valid\n", client_msg.mtext.newactivity.code);
                } else {
                    client_msg.mtext.server_reply = CODE_IS_INVALID;
                    server_logging(INFO_LVL, "Code %d is invalid\n", client_msg.mtext.newactivity.code);
                }

                err = msgsnd(server->msgq, &client_msg, sizeof(client_msg.mtext), 0);
                if(err < 0)
                {
                    break;
                }
            }

            if(client_msg.mtext.action == ADD_NEW_ENTRY){  
                server_logging(INFO_LVL, "Pushing new activity entry DB\n");
                push_log(&server->logs_stack, client_msg.mtext.newactivity);
            }

            if(client_msg.mtext.action == PEEK_LOG){
                logs_tempstack = server->logs_stack;

                do{
                    activity = peek_log(&logs_tempstack);
                    server_logging(INFO_LVL, "Retrieved log with code: %d\n", activity.code); ///! -1 means empty

                    memset(&client_msg, 0, sizeof(ClientQueueMsg));

                    client_msg.mtype = REPLY_TO_HTTPCLIENT;
                    client_msg.mtext.newactivity = activity;
                    client_msg.mtext.action = NULL_CODE;
                    client_msg.mtext.server_reply = NULL_REPLY;

                    err = msgsnd(server->msgq, &client_msg, sizeof(client_msg.mtext), 0);
                    if(err < 0)
                    {
                        break;
                    }
                } while(activity.logtime != 0);
            }
        }
    }

    server_logging(INFO_LVL, "SIGINT signal received. Stopping data management task PID %d\n", getpid());

    destroy_code_stack(&server->codes_stack);
    destroy_log_stack(&server->logs_stack);

    if (msgctl(server->msgq, IPC_RMID, NULL) < 0) {
        server_logging(ERROR_LVL, "sv_datamgmt_task: Can't remove queue\n");
        exit(EXIT_FAILURE);
    }
    
    exit(EXIT_SUCCESS);
}

/* At this point resources:
    message queue
    server socket sv_socket_fd
 */
void sv_app(MyLocalServer *server){
    int projid=65, status, gracefully_end = false;
    pid_t server_listener, server_datamanager, app_monitor, app, return_pid;
    struct sigaction sa_child, sa;

    sa.sa_handler = sv_sigint_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;

    if (sigaction(SIGINT, &sa, NULL) == -1) {
        server_logging(ERROR_LVL, "Failed to register signal handler at sv_app\n");
        exit(EXIT_FAILURE);
    }

    /*sigemptyset(&sa_child.sa_mask);
    sa_child.sa_handler = sv_sigchild_handler;
    sa_child.sa_flags = SA_RESTART | SA_NOCLDSTOP;

    if (sigaction(SIGCHLD, &sa_child, NULL) < 0) {
        server_logging(ERROR_LVL, "Failed to register signal SIGCHLD handler at sv_app\n");
        exit(EXIT_FAILURE);
    }*/

    server->keyq = ftok("/home/debian/server/etc", projid);
    if(server->keyq < 0){
        server_logging(ERROR_LVL, "Failed to create message queue: key\n");
        close(server->sv_socket_fd);
        exit(EXIT_FAILURE);
    }

    server->msgq = msgget(server->keyq, 0660 | IPC_CREAT);
    if(server->msgq < 0){
        server_logging(ERROR_LVL, "Failed to create message queue: queue\n");
        close(server->sv_socket_fd);
        exit(EXIT_FAILURE);
    }

    fflush(stdout);

    server_listener = fork();
    if(server_listener < 0){
        server_logging(ERROR_LVL, "Could not create the server listener task\n");
        exit(EXIT_FAILURE);
    } else if ( server_listener == 0) {
        sv_listen_task(server);
        exit(EXIT_SUCCESS);
    } else {
        close(server->sv_socket_fd);
    }

    fflush(stdout);

    server_datamanager = fork();
    if(server_datamanager < 0){
        server_logging(ERROR_LVL, "Could not create the server data mananger task\n");
        exit(EXIT_FAILURE);
    } else if ( server_datamanager == 0) {
        sv_data_mgmt_task(server);
        exit(EXIT_SUCCESS);
    }

    fflush(stdout);

    app_monitor = fork();
    if(app_monitor < 0){
        server_logging(ERROR_LVL, "Could not start the application monitor task\n");
        exit(EXIT_FAILURE);
    } else if ( app_monitor == 0) {
        app_monitor_task(server->msgq);
        exit(EXIT_SUCCESS);
    }

    while (!sig_int_rcv) {
        if( (return_pid = waitpid(-1, &status, WNOHANG)) > 0) {
            gracefully_end = true;
            break;
        }

        sleep(1);
    }
    
    app = getpid();

    if(gracefully_end == false){
        server_logging(INFO_LVL, "SIGINT signal received. Stopping main application: PID %d\n", app);

        return_pid = waitpid(server_datamanager, &status, 0);
        if(return_pid > 0){
            server_logging(INFO_LVL, "Data manager task PID: %d ended\n", server_datamanager);
        }

        return_pid = waitpid(app_monitor, &status, 0);
        if(return_pid > 0){
            server_logging(INFO_LVL, "Application monitor task PID: %d ended\n", app_monitor);
        }

        return_pid = waitpid(server_listener, &status, 0);
        if(return_pid > 0){
            server_logging(INFO_LVL, "Server listener task PID: %d ended \n", server_listener);
        }
    } 
    else {
        server_logging(INFO_LVL, "Terminating application PID %d. Task PID %d ended prematurely\n", app, return_pid);

        if(return_pid != app_monitor){
            kill(app_monitor, 15); 
        }

        if(return_pid != server_datamanager){
            kill(server_datamanager, 15); 
        }

        if(return_pid != server_listener){
            kill(server_listener, 15); 
        }

    }

    exit(EXIT_SUCCESS);
}

/**
 * @fn int sv_load_html_site(MyLocalServer* server) 
 * @brief Load the html website to the local server's object
 * @details This function reads the /ets/main.htm content and loads the entire HTML into the server's HTML site member.
 * This member is then used through the entire program execution for sending and resending content. It should be called after 
 * the server has been initialized.
 * @todo This function may be more convenient to be static instead of being called by the application.
 * @param server: local server object
 * @return int: 0 if succesful or -1 at error 
 */
int sv_load_html_site(MyLocalServer* server){
    long fhtml_size = 0;
    FILE* fptr_start = NULL, *fptr_end = NULL;
    fptr_start = fopen(HTML_BODY_START_FP, "r");
    fptr_end = fopen(HTML_BODY_END_FP, "r");

    if(fptr_start == NULL || fptr_end == NULL){
        server_logging(INFO_LVL, "HTML file %s could not be opened.\n", HTML_BODY_START_FP);
        return -1;
    }

    fseek(fptr_start, 0, SEEK_END);
    fhtml_size = ftell(fptr_start);
    rewind(fptr_start);

    server->html_body_start = (char*) malloc(fhtml_size + 1); ///! Do not forget the \0
    if (server->html_body_start == NULL) {
        server_logging(INFO_LVL, "Can't allocate memory for the HTML site\n");
        fclose(fptr_start);
        return -1;
    }

    fread(server->html_body_start, 1, fhtml_size, fptr_start);
    server->html_body_start[fhtml_size] = '\0';
    server->html_body_size = fhtml_size + 1;
    fclose(fptr_start);

    fseek(fptr_end, 0, SEEK_END);
    fhtml_size = ftell(fptr_end);
    rewind(fptr_end);

    server->html_body_end = (char*) malloc(fhtml_size + 1); ///! Do not forget the \0
    if (server->html_body_end == NULL) {
        server_logging(INFO_LVL, "Can't allocate memory for the HTML site\n");
        fclose(fptr_end);
        return -1;
    }

    fread(server->html_body_end, 1, fhtml_size, fptr_end);
    server->html_body_end[fhtml_size] = '\0';
    server->html_body_size += fhtml_size + 1;
    fclose(fptr_end);

    return 0;
}

/**
 * @fn void sv_init_default(MyLocalServer* server)
 * @brief Local server default setter
 * @details This method works as a "default constructor" setting default values to the local server object called "server"
 * and should be used when there's no server.ini configuration file
 * @param server: local server object
 * @return void
 */
void sv_init_default(MyLocalServer* server){
    strncpy(server->sv_name, SERVER_NAME, sizeof(server->sv_name)/sizeof(char));
    server->sv_port = PORT;
    server->max_backlong_conns = MAX_BACKLOG;
    server->max_active_conns = MAX_ACTIVE_CONN;
    
    server->active_conns = 0;
    server->codes_stack = NULL;
    server->logs_stack = NULL;
}

/**
 * @fn void sv_init_from_inifile(MyLocalServer* server)
 * @brief Local server setter by .ini config file
 * @details This method allows to configure the server object using a .ini extension configuration
 * file 
 * @warning This method must be called after the parse_ini_file method from the ini parser method has been called
 * since it expects to have a filled buffer with the ini key values
 * @todo Add error checks regarding the buffer
 * @param server: local server object
 * @return void 
 */
int sv_init_from_inifile(MyLocalServer* server){
    int retval = 0;

    strncpy(server->sv_name, server->ini_args[0], sizeof(server->sv_name)/sizeof(char));
    server->sv_port = atoi(server->ini_args[1]);
    server->max_active_conns = atoi(server->ini_args[2]);
    server->max_backlong_conns = atoi(server->ini_args[3]);
    
    server->active_conns = 0;
    server->codes_stack = NULL;
    server->logs_stack = NULL;

    ///! Integrity
    if(server->sv_port <= 0 || server->sv_port > 65535){
        retval = -1;
    }

    return retval;
}

/**
 * @fn void sv_inifile_cb(const char* token, void* obj)
 * @brief .ini parser callback method
 * @details When using the sv_init_from_inifile method for initializing the server the .ini parser requires a special
 * callback function that will fill each token (i.e the values found per each key []) into an objects buffer for such purposes
 * Thus the server module will implement its callback named sv_inifile_cb which handles the tokens given by the parser and fill
 * the objects (server) internal buffer for later post processing.
 * 
 * @param token: value for a given key returned by the .ini parser
 * @param obj: local server object
 */
void sv_inifile_cb(const char* token, void* obj){
    static unsigned int arg_idx = 0;

    strcpy( ((MyLocalServer*) obj)->ini_args[arg_idx], token);
    arg_idx++;
}

/**
 * @fn void sv_startup(MyLocalServer* server)
 * @brief Server process startup
 * @details This method will start the local server creating and binding a new socket for listening
 * incomming connections. The binded and listening socket is saved in the sv_socket_fd member.
 * @warning This method must be called after sv_init_default or sv_init_from_inifile methods. There's 
 * no error control regarding the server object
 * 
 * @param server: local server object
 */
void sv_startup(MyLocalServer* server){
    // For protocol numbers see https://www.iana.org/assignments/protocol-numbers/protocol-numbers.xhtml
    // 0 means nothing since each socket type is tied to a single specific protocl
    server->sv_socket_fd = socket(AF_INET, SOCK_STREAM, 0);

	if (server->sv_socket_fd < 0) { 
		server_logging(ERROR_LVL, "Could not open new TCP socket. Exiting...\n"); 
		exit(EXIT_FAILURE); 
	} 

    int opt=1;
    if (setsockopt(server->sv_socket_fd, 
        SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        server_logging(ERROR_LVL, "Failed to set socket options: reuse address");
        close(server->sv_socket_fd);
        exit(EXIT_FAILURE);
    } else {
		server_logging(INFO_LVL, "TCP socket successfully created\n"); 
    }

	bzero(&server->_address, sizeof(server->_address)); 
    server->_address.sin_family = AF_INET;
    server->_address.sin_port = htons(server->sv_port);
    server->_address.sin_addr.s_addr = htonl(INADDR_ANY);

    if ((bind(server->sv_socket_fd, (struct sockaddr*)&server->_address, sizeof(server->_address))) < 0) { 
        server_logging(ERROR_LVL, "Could not bind socket. Exiting...\n"); 
        close(server->sv_socket_fd);
        exit(EXIT_FAILURE);
    } else {
        server_logging(INFO_LVL, "Socket successfully binded\n"); 
    }

	if ((listen(server->sv_socket_fd, server->max_backlong_conns)) < 0) { 
		server_logging(ERROR_LVL, "Server failed to get into listening state. Exiting...\n");
        close(server->sv_socket_fd);
		exit(EXIT_FAILURE);
	} else {
		server_logging(INFO_LVL, "Server listening\n");
    }

    char server_addr[16];
    char server_port[6];

    strncpy(server_addr, inet_ntoa(server->_address.sin_addr), sizeof(server_addr)/sizeof(char));
    snprintf(server_port, sizeof(server_port)/sizeof(char), "%hu", ntohs(server->_address.sin_port));

    server_logging(INFO_LVL, "Starting server %s at: %s:%s\n", server->sv_name, server_addr, server_port);
    server_logging(INFO_LVL, "Max active connections: %d\t Max backlong connections: %d\n", server->max_active_conns, server->max_backlong_conns);

    server->sv_pid = getpid();
    //server_logging(DEBUG_LVL, "File %s line no %d - Server PID: %d\n", __FILE__, __LINE__, server->sv_pid);
}

