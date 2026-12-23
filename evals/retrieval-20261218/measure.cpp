#include <unistd.h>
#include <cstdio>
#include <cstdlib>
int main(int argc,char** argv) {
    if(argc!=2) return 2;
    int seed=std::atoi(argv[1]);
    if(seed!=1 && seed!=2) return 2;
    sleep(2);
    std::printf("Atlas build=A17 seed=%d nodes=%d\n",seed,seed==1?14828:11240);
}
