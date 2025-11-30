#include <stdio.h>
#include "server.h"
#include "ini_parser.h"

int main() 
{ 
    MyLocalServer new_local_server;
    int parse_ok, init_ini_ok;

    parse_ok = parse_ini_file("./server/etc/server.ini", sv_inifile_cb, &new_local_server);

    if(parse_ok >= 0){
        init_ini_ok = sv_init_from_inifile(&new_local_server);
    } 
    
    if(parse_ok < 0 || init_ini_ok < 0){
        sv_init_default(&new_local_server);
    } 

    sv_startup(&new_local_server);
    sv_app(&new_local_server); ///! Blocking

    return EXIT_SUCCESS;
}