// How far it is towards an address from each of two dozen ports, as the native route finds out before a
// stream: paths ADDRESS [PORT] [MILLISECONDS]. Nothing it sends gets as far as the address.

#include "stream/nvst/PortRace.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>

int main(int argc, char** argv)
{
    if (argc < 2) return 2;
    kumori::PortRace race;
    race.start(kumori::Peer::of(argv[1], std::uint16_t(argc > 2 ? std::atoi(argv[2]) : 5004)));
    std::this_thread::sleep_for(std::chrono::milliseconds(argc > 3 ? std::atoi(argv[3]) : 300));
    const auto began = std::chrono::steady_clock::now();
    const auto socket = race.take();
    std::printf("%s | stopped in %.1f ms, %s\n", race.told().constData(), std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count(), socket ? "a socket" : "none");
}
