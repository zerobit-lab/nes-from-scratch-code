#include "nes/mapper.hpp"

#include <stdexcept>

namespace nes {

std::unique_ptr<Mapper> make_nrom(Cartridge&);

std::unique_ptr<Mapper> Mapper::create(Cartridge& c) {
    if (c.mapper_id == 0) {
        return make_nrom(c);
    }
    throw std::runtime_error("unsupported mapper " + std::to_string(c.mapper_id));
}

}  // namespace nes
