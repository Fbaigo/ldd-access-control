/**
 * @file server.h
 * @brief server module include file
*/

#ifndef __SERVER_H__
#define __SERVER_H__

#include <stdio.h> 
#include <string.h> 

#include <netdb.h> 
#include <stdlib.h> 
#include <stdbool.h>
#include <unistd.h>

#include <arpa/inet.h>
#include <netinet/in.h> 
#include <sys/socket.h> 
#include <sys/types.h>
#include <sys/queue.h>

#include <stdarg.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/ipc.h>
#include <sys/msg.h>

#include <sys/mman.h>
#include <sys/stat.h>        /* For mode constants */
#include <fcntl.h>           /* For O_* constants */
#include <errno.h>

#include "data_mgmt.h"

///! @brief Server errors
#define SOCKET_ERR          -255
#define BIND_ERR            -254
#define LISTEN_ERR          -253
#define CLIENT_CONN_ERR     -155

///! @brief This is defined in a config.ini file
#define MAX_BACKLOG         10
#define MAX_ACTIVE_CONN     1
#define PORT                8887
#define SERVER_NAME         "My local server\0"
#define WELCOME_MSG         "Datalog application rev 1.0\nWelcome\n\0"
#define HTML_BODY_START_FP  "./server/etc/body_start.htm"
#define HTML_BODY_END_FP    "./server/etc/body_end.htm"

#define INFO_LVL            "INFO"
#define WARN_LVL            "WARN"
#define ERROR_LVL           "ERROR"
#define DEBUG_LVL           "DEBUG"

/** 
* @struct MyLocalServer
* @brief local server object
* @var MyLocalServer::ini_args
* Cantidad de jugadores (utilizado por el servidor).
* @var config::MINAS
* *Cantidad de minas a generar.
* @var config::WIDTH
* *Ancho de la ventana.
* @var config::HEIGHT
* *Alto de la ventana.
*/
typedef struct MyLocalServer {
    // args from ini file
    char ini_args[4][30];

    // Configuration
    char sv_name[25];
    uint16_t sv_port;
    uint16_t max_backlong_conns;
    uint16_t max_active_conns;

    // Application data
    CodesNode *codes_stack;             ///! Requires free
    LogsNode *logs_stack;               ///! Requires free

    // Binding
    int sv_socket_fd;                   ///! Requires close()
    pid_t sv_pid;
    struct sockaddr_in _address;        

    // Connected client
    struct sockaddr_in _cli_addr;       
    char cli_addr_readable[25];
    int cli_socket_fd;                  ///! Requires close()
    pid_t cli_pid;
    uint32_t active_conns;

    // website
    char *html_body_start;              ///! Requires free()
    char *html_body_end;                ///! Requires free()
    uint32_t html_body_size;

    // Message queue
    key_t keyq;
    int msgq;
} MyLocalServer;

///! Init
void sv_init_default(MyLocalServer* server);
int sv_init_from_inifile(MyLocalServer* server);
void sv_inifile_cb(const char* token, void* obj);
int sv_load_html_site(MyLocalServer* server);
void sv_startup(MyLocalServer* server);

///! Tasks
static void sv_listen_task(MyLocalServer *server);
static void server_post_accept_task(MyLocalServer* server);
static void sv_data_mgmt_task(MyLocalServer *server);

///! App
void sv_app(MyLocalServer* server);

#endif