#include "nes/mapper.hpp"

#include <stdexcept>

namespace nes {

std::unique_ptr<Mapper> make_nrom(Cartridge&);
std::unique_ptr<Mapper> make_mmc1(Cartridge&);
std::unique_ptr<Mapper> make_uxrom(Cartridge&);
std::unique_ptr<Mapper> make_cnrom(Cartridge&);
std::unique_ptr<Mapper> make_mmc3(Cartridge&);

std::unique_ptr<Mapper> Mapper::create(Cartridge& c) {
    switch (c.mapper_id) {
    case 0:
        return make_nrom(c);
    case 1:
        return make_mmc1(c);
    case 2:
        return make_uxrom(c);
    case 3:
        return make_cnrom(c);
    case 4:
        return make_mmc3(c);
    default:
        throw std::runtime_error("unsupported mapper " + std::to_string(c.mapper_id));
    }
}

}  // namespace nes
