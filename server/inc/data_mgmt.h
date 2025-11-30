#ifndef __CLIENT_APP_H__
#define __CLIENT_APP_H__

#include <string.h>
#include <stdint.h>
#include <time.h>
#include <stdbool.h>
#include <stdlib.h>

#define APP_CODES_LEN   5   ///! 4 digit number + null char
#define APP_DATE_LEN    11  ///! dd/MM/YY + null char
#define APP_TIME_LEN    9   ///! hh:mm:ss + null char
#define APP_CODE_STATUS 10   ///! Válido or Inválido: max 8 char + null char    

typedef enum ServerActions {
    ADD_NEW_CODE,       ///! CodesNode    
    DEL_CODE,           ///! CodesNode
    POP_CODE,           ///! CodesNode
    PEEK_CODE,          ///! CodesNode
    VALIDATE_CODE,      ///! CodesNode
    ADD_NEW_ENTRY,      ///! LogsNode
    PEEK_LOG,           ///! LogsNode
    NULL_CODE
} ServerActions;

typedef enum ServerReplies {
    NULL_REPLY,
    CODE_IS_VALID=1,
    CODE_IS_INVALID,
    NO_REPLY
} ServerReplies;

typedef struct ActivityEntry {
    struct tm* logtime;
    int32_t code;
    char log_date[APP_DATE_LEN];
    char log_time[APP_TIME_LEN];
    char log_code[APP_CODES_LEN];
    char code_status[APP_CODE_STATUS];
} ActivityEntry;

typedef struct ClientMsg {
    ServerReplies server_reply;
    int32_t newcode;
    ActivityEntry newactivity;
    enum ServerActions action;
} ClientMsg;

typedef struct ClientQueueMsg {
    long mtype;
    ClientMsg mtext;
} ClientQueueMsg;

typedef struct CodesNode {
    int32_t code;
    struct CodesNode *next;
} CodesNode;

typedef struct LogsNode {
    struct ActivityEntry log_data;
    struct LogsNode *next;
} LogsNode;

void push_code(CodesNode **stack, int32_t code);
int32_t pop_code(CodesNode **stack);
bool delete_code(CodesNode **stack, int32_t code);
void destroy_code_stack(CodesNode **stack);
int32_t peek_code(CodesNode **stack);
bool validate_code(CodesNode **stack, int32_t code);

void push_log(LogsNode **stack, struct ActivityEntry log_data);
ActivityEntry pop_log(LogsNode **stack);
ActivityEntry peek_log(LogsNode **temp_stack);
void destroy_log_stack(LogsNode **stack);

#endif