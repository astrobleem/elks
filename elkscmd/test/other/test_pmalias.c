#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <linuxmt/mem.h>

static int out,mem;
static void say(const char *p){write(out,p,strlen(p));}
static void check(int ok,const char *reason){
 if(!ok){say("PM ALIAS FAIL: ");say(reason);say("\n");exit(1);}
}
int main(void){
 unsigned short data,x,a,v;
 unsigned int loop;
 unsigned char __far *p;
 unsigned long call;
 pid_t child;
 int status;
 out=open("/dev/ttyS0",O_WRONLY|O_NOCTTY);
 if(out<0) return 2;
 mem=open("/dev/kmem",O_RDONLY);
 check(mem>=0,"open kmem");
 for(loop=0;loop<300;loop++){
  check(!_fmemalloc(1,&data),"allocate writable segment");
  p=(unsigned char __far *)((unsigned long)data<<16);
  p[0]=0xb8;p[1]=0x78;p[2]=0x56;p[3]=0xcb;
  a=x=data;
  check(!ioctl(mem,MEM_GETEXEC,&x)&&x&&x!=data,"create code alias");
  check(!ioctl(mem,MEM_GETEXEC,&a)&&a==x,"repeat alias");
  call=(unsigned long)x<<16;
  __asm__ volatile("lcall *%1":"=a"(v):"m"(call):"memory","cc");
  check(v==0x5678,"execute through alias");
  p[1]=0x34;
  __asm__ volatile("lcall *%1":"=a"(v):"m"(call):"memory","cc");
  check(v==0x5634,"shared backing bytes");
  if(!loop){
   child=fork(); check(child!=(pid_t)-1,"fork");
   if(!child){
    a=data;
    _exit((ioctl(mem,MEM_GETEXEC,&a)<0&&errno==EACCES)?0:1);
   }
   check(wait(&status)==child&&!status,"reject other process's allocation");
  }
  check(!_fmemfree(data),"free backing segment");
  a=data;
  check(ioctl(mem,MEM_GETEXEC,&a)<0&&errno==EACCES,"released segment ownership");
 }
 say("PM ALIAS PASS\n");
 return 0;
}
