#include <iostream>
#include <fstream>
#include <regex>
#include <vector>
#include <cstdint>
#include <thread>
#include <chrono>

#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

constexpr const char* SHM_NAME = "/spdlog_shm_example";
constexpr size_t SHM_SIZE = 4096;

struct Block
{
    uint32_t loop = 0;
    uint32_t start = 0;
    uint32_t end = 0;
    uint32_t sp_st = 0;
    uint32_t sp_e = 0;

    std::vector<std::pair<uint32_t, uint32_t>> addr_data;
};

//=============================================================
class SharedMemoryWriter
{
public:
    SharedMemoryWriter()
    {
        fd = shm_open(SHM_NAME, O_CREAT | O_RDWR, 0666);
        if (fd < 0)
        {
            perror("shm_open");
            exit(1);
        }

        ftruncate(fd, SHM_SIZE);

        ptr = mmap(nullptr, SHM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (ptr == MAP_FAILED)
        {
            perror("mmap");
            exit(1);
        }

        shm = static_cast<uint32_t*>(ptr);
    }

    ~SharedMemoryWriter()
    {
        munmap(ptr, SHM_SIZE);
        close(fd);
    }

    void wait_until_ready() const
    {
        while (shm[0] != 2)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
        }
    }

    void write(const Block& blk)
    {
        // wait here (BLOCKING)
        wait_until_ready();

        // write data first
        for (const auto& [addr, data] : blk.addr_data)
        {
            if (addr < blk.start || addr > blk.end)
                continue;

            size_t index = 5 + ((addr - blk.start) / 4);
            shm[index] = data;
        }

        // metadata
        shm[1] = blk.start;
        shm[2] = blk.end;
        shm[3] = blk.sp_st;
        shm[4] = blk.sp_e;

        // commit
        shm[0] = blk.loop;

        std::cout << "Wrote block with loop=" << blk.loop << "\n";
    }

private:
    int fd;
    void* ptr;
    uint32_t* shm;
};

//=============================================================

bool parse_control_line(const std::string& line, Block& blk)
{
    std::regex rgx(R"(loop=(\d+)\s+start=0x([0-9A-Fa-f]+)\s+end=0x([0-9A-Fa-f]+)\s+sp_st=0x([0-9A-Fa-f]+)\s+sp_e=0x([0-9A-Fa-f]+))");
    std::smatch match;

    if (std::regex_search(line, match, rgx))
    {
        blk.loop  = std::stoul(match[1]);
        blk.start = std::stoul(match[2], nullptr, 16);
        blk.end   = std::stoul(match[3], nullptr, 16);
        blk.sp_st = std::stoul(match[4], nullptr, 16);
        blk.sp_e  = std::stoul(match[5], nullptr, 16);
        return true;
    }
    return false;
}

bool parse_data_line(const std::string& line, uint32_t& addr, uint32_t& data)
{
    std::regex rgx(R"(address=0x([0-9A-Fa-f]+)\s+data=0x([0-9A-Fa-f]+))");
    std::smatch match;

    if (std::regex_search(line, match, rgx))
    {
        addr = std::stoul(match[1], nullptr, 16);
        data = std::stoul(match[2], nullptr, 16);
        return true;
    }
    return false;
}

//=============================================================

int main(int argc, char* argv[])
{
    if (argc < 2)
    {
        std::cerr << "Usage: " << argv[0] << " <logfile>\n";
        return 1;
    }

    std::ifstream file(argv[1]);
    if (!file)
    {
        std::cerr << "Failed to open file\n";
        return 1;
    }

    SharedMemoryWriter shm;

    std::string line;
    Block current;
    bool collecting = false;

    while (std::getline(file, line))
    {
        Block new_block;

        if (parse_control_line(line, new_block))
        {
            if (collecting)
            {
                shm.write(current);  // blocks until ready
                current = Block{};
            }

            current = new_block;
            collecting = true;
            continue;
        }

        if (collecting)
        {
            uint32_t addr, data;
            if (parse_data_line(line, addr, data))
            {
                current.addr_data.emplace_back(addr, data);
            }
        }
    }

    if (collecting)
    {
        shm.write(current);
    }

    return 0;
}


