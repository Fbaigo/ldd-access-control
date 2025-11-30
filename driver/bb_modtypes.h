#ifndef __BB_MODTYPES_H__
#define __BB_MODTYPES_H__

#define BB_MAXCODE_LEN  6   ///! Current format is XXXX*\0
#define BB_COMMAND_LEN  3   ///! Command structure

/* For the device driver and the application. Write commands */
typedef enum {
    FORBIDDEN=0,
    BEEP,
    GREEN_LED_ON,
    RED_LED_ON,
    ORANGE_LED_ON
} ac_supported_cmds;

struct ac_arguments {
    unsigned char command;
    unsigned char msec;     ///! Multiple of 10 ms
};

#endif