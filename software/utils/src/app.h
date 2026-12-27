#ifndef DIGMO_APP_H
#define DIGMO_APP_H

/* Parse the command line, open the port (or auto-detect), check the device, run the command.
   Returns a DIGMO_EXIT_* code. */
int digmo_main(int argc, char **argv);

#endif
