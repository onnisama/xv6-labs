#include "kernel/types.h"
#include "user/user.h"

void
sieve(int input)
{
  int prime;
  int number;
  int output[2];

  if(read(input, &prime, sizeof(prime)) != sizeof(prime)){
    close(input);
    return;
  }
  printf("prime %d\n", prime);

  if(pipe(output) < 0){
    fprintf(2, "primes: pipe failed\n");
    close(input);
    return;
  }

  if(fork() == 0){
    close(input);
    close(output[1]);
    sieve(output[0]);
    close(output[0]);
    exit(0);
  }

  close(output[0]);
  while(read(input, &number, sizeof(number)) == sizeof(number)){
    if(number % prime != 0)
      write(output[1], &number, sizeof(number));
  }
  close(input);
  close(output[1]);
  wait(0);
}

int
main(int argc, char *argv[])
{
  int numbers[2];
  int number;

  if(pipe(numbers) < 0){
    fprintf(2, "primes: pipe failed\n");
    exit(1);
  }
  for(number = 2; number <= 35; number++)
    write(numbers[1], &number, sizeof(number));
  close(numbers[1]);
  sieve(numbers[0]);
  exit(0);
}
