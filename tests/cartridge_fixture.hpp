#pragma once
#include "world.hpp"
#include "cart_index.hpp"

namespace campaign {
static bool openCart(const char* path){
    if(!openIndex(path))return false;
    bank.hasTurns=compactBank;
    return true;
}
}
