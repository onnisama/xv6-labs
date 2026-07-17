#include "kernel/types.h"
#include "kernel/param.h"
#include "user/user.h"

void
run(char *command[])
{
  if(fork() == 0){
    exec(command[0], command);
    fprintf(2, "xargs: exec %s failed\n", command[0]);
    exit(1);
  }
  wait(0);
}

int
main(int argc, char *argv[])
{
  char line[512];
  char *command[MAXARG];
  char ch;
  int i;
  int length = 0;

  if(argc < 2 || argc >= MAXARG){
    fprintf(2, "usage: xargs command [args ...]\n");
    exit(1);
  }
  for(i = 1; i < argc; i++)
    command[i - 1] = argv[i];
  command[argc - 1] = line;
  command[argc] = 0;

  while(read(0, &ch, 1) == 1){
    if(ch == '\n'){
      line[length] = 0;
      run(command);
      length = 0;
    } else if(length < sizeof(line) - 1) {
      line[length++] = ch;
    } else {
      fprintf(2, "xargs: input line too long\n");
      exit(1);
    }
  }
  if(length > 0){
    line[length] = 0;
    run(command);
  }
  exit(0);
}
