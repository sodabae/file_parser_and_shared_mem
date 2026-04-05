#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <cstdint>
#include <iostream>

int main()
{
    int fd = shm_open("/spdlog_shm_example", O_RDWR, 0666);
    if (fd < 0)
    {
        perror("shm_open");
        return 1;
    }

    void* ptr = mmap(nullptr, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (ptr == MAP_FAILED)
    {
        perror("mmap");
        return 1;
    }

    uint32_t* shm = static_cast<uint32_t*>(ptr);

    shm[0] = 2;

    std::cout << "Set shm[0] = 2\n";

    munmap(ptr, 4096);
    close(fd);
}
