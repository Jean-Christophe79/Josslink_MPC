// Premier programme pour la MPC : dit bonjour et décrit la machine (ne touche à rien).
#include <cstdio>
#include <fstream>
#include <string>
#include <thread>
#include <sys/utsname.h>
int main() {
    utsname u; uname(&u);
    std::printf("Bonjour de MPCSeq ! Machine %s, Linux %s, %u cœurs vus par le C++\n",
                u.machine, u.release, std::thread::hardware_concurrency());
    std::ifstream f("/proc/cpuinfo"); std::string l;
    while (std::getline(f, l)) if (l.rfind("model name", 0) == 0 || l.rfind("Hardware", 0) == 0) { std::printf("%s\n", l.c_str()); break; }
    return 0;
}
