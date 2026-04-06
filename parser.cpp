#include <iostream>
#include <fstream>
#include <sstream>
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

    uint32_t log_first_addr = 0x1000U;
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
        shm_unlink(SHM_NAME);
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

            size_t index = 5 + ((addr - blk.log_first_addr) / 4);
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
    // Quick filter
    if (line.find("loop=") == std::string::npos)
        return false;

    // -------- loop --------
    {
        auto pos = line.find("loop=");
        if (pos != std::string::npos)
        {
            pos += 5; // move past "loop="

            size_t end = pos;
            while (end < line.size() && isdigit(line[end]))
                ++end;

            std::string val = line.substr(pos, end - pos);
            blk.loop = std::stoul(val);
        }
    }

    // -------- start --------
    {
        auto pos = line.find("start=");
        if (pos != std::string::npos)
        {
            pos += 6;

            size_t end = pos;
            while (end < line.size() &&
                   (isxdigit(line[end]) || line[end] == 'x' || line[end] == 'X'))
                ++end;

            std::string val = line.substr(pos, end - pos);
            blk.start = std::stoul(val, nullptr, 16);
        }
    }

    // -------- end --------
    {
        auto pos = line.find("end=");
        if (pos != std::string::npos)
        {
            pos += 4;

            size_t end = pos;
            while (end < line.size() &&
                   (isxdigit(line[end]) || line[end] == 'x' || line[end] == 'X'))
                ++end;

            std::string val = line.substr(pos, end - pos);
            blk.end = std::stoul(val, nullptr, 16);
        }
    }

    // -------- sp_st --------
    {
        auto pos = line.find("sp_st=");
        if (pos != std::string::npos)
        {
            pos += 6;

            size_t end = pos;
            while (end < line.size() &&
                   (isxdigit(line[end]) || line[end] == 'x' || line[end] == 'X'))
                ++end;

            std::string val = line.substr(pos, end - pos);
            blk.sp_st = std::stoul(val, nullptr, 16);
        }
    }

    // -------- sp_e --------
    {
        auto pos = line.find("sp_e=");
        if (pos != std::string::npos)
        {
            pos += 5;

            size_t end = pos;
            while (end < line.size() &&
                   (isxdigit(line[end]) || line[end] == 'x' || line[end] == 'X'))
                ++end;

            std::string val = line.substr(pos, end - pos);
            blk.sp_e = std::stoul(val, nullptr, 16);
        }
    }

    return true;
}

//-------------------------------------------------------------

bool parse_data_line(const std::string& line, uint32_t& addr, uint32_t& data)
{
    std::string addrStr = "address=";
    if (line.find(addrStr.c_str()) == std::string::npos)
        return false;

    bool found_addr = false;
    bool found_data = false;

    // -------- address --------
    {
        auto pos = line.find(addrStr.c_str());
        if (pos != std::string::npos)
        {
            pos += addrStr.size();

            size_t end = pos;
            while (end < line.size() &&
                   (isxdigit(line[end]) || line[end] == 'x' || line[end] == 'X'))
                ++end;

            std::string val = line.substr(pos, end - pos);
            addr = std::stoul(val, nullptr, 16);
            found_addr = true;
        }
    }

    // -------- data --------
    {
        std::string_view dataStr = "data=";
        auto pos = line.find(dataStr);
        if (pos != std::string::npos)
        {
            pos += dataStr.size();

            size_t end = pos;
            while (end < line.size() &&
                   (isxdigit(line[end]) || line[end] == 'x' || line[end] == 'X'))
                ++end;

            std::string val = line.substr(pos, end - pos);
            data = std::stoul(val, nullptr, 16);
            found_data = true;
        }
    }

    return found_addr && found_data;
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


