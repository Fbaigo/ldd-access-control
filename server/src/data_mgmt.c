#include "data_mgmt.h"

/* Valid codes recording */
void push_code(CodesNode **stack, int32_t code){
    CodesNode *new;
    new = (CodesNode*) malloc(sizeof(CodesNode));

    if(new == NULL)
        return;

    new->code = code;
    new->next = *stack;
    *stack = new;
}

///! Do not use the stack but instead a temporal stack pointer
int32_t peek_code(CodesNode **temp_stack){
    int32_t code = -1;

    if(*temp_stack != NULL){
        code = (*temp_stack)->code;
        *temp_stack = (*temp_stack)->next;
    }
    return code;
}

int32_t pop_code(CodesNode **stack){
    int32_t code = -1;
    CodesNode *temp;

    if(*stack != NULL){
        code = (*stack)->code;
        temp = *stack;
        *stack = (*stack)->next;
        free(temp);
    }
    return code;
}

bool delete_code(CodesNode **stack, int32_t code){
    CodesNode *temp, *prev;
    bool found = false;

    temp = (*stack);
    prev = temp;    ///! just in case

    while(temp != NULL && temp->code != code){
        prev = temp;
        temp = temp->next;
    }

    if(temp != NULL && temp->code == code){
        found = true;

        if(temp == (*stack)){
            *stack = temp->next;
        } 
        else {
            prev->next = temp->next;
        }
        free(temp);
    }

    return found;
}

bool validate_code(CodesNode **stack, int32_t code){
    CodesNode *temp;
    bool is_valid = false;

    temp = (*stack);

    while(temp != NULL && temp->code != code){
        temp = temp->next;
    }

    if(temp != NULL && temp->code == code){
        is_valid = true;
    }

    return is_valid;
}

void destroy_code_stack(CodesNode **stack){
    CodesNode *temp;

    while(*stack != NULL){
        temp = *stack;
        *stack = (*stack)->next;
        free(temp);
    }
}

/* Activity logging */
void push_log(LogsNode **stack, struct ActivityEntry log_data){
    LogsNode *new;
    new = (LogsNode*) malloc(sizeof(LogsNode));

    if(new == NULL)
        return;

    memset(new, 0, sizeof(LogsNode));

    ///! Raw data
    new->log_data.logtime = log_data.logtime;
    new->log_data.code = log_data.code;
    ///! Strings
    strcpy(new->log_data.code_status, log_data.code_status);
    strcpy(new->log_data.log_code, log_data.log_code);
    strcpy(new->log_data.log_date, log_data.log_date);
    strcpy(new->log_data.log_time, log_data.log_time);

    new->next = *stack;
    *stack = new;
}

ActivityEntry pop_log(LogsNode **stack){
    ActivityEntry log_data;
    LogsNode *temp;

    memset(&log_data, 0, sizeof(ActivityEntry));

    if(*stack != NULL){
        log_data = (*stack)->log_data;
        temp = *stack;
        *stack = (*stack)->next;
        free(temp);
    }
    return log_data;
}

///! Do not use the stack but instead a temporal stack pointer
ActivityEntry peek_log(LogsNode **temp_stack){
    ActivityEntry activity;
    memset(&activity, 0, sizeof(ActivityEntry));

    if(*temp_stack != NULL){
        activity = (*temp_stack)->log_data;
        *temp_stack = (*temp_stack)->next;
    }
    return activity;
}

void destroy_log_stack(LogsNode **stack){
    LogsNode *temp;

    while(*stack != NULL){
        temp = *stack;
        *stack = (*stack)->next;
        free(temp);
    }
}