#include "value.hpp"
namespace bindgen {
#include "rules.inc"
Rules::Rules() { facts = std::make_unique<const Facts>(); }
Rules::~Rules() { facts.reset(); }
} // namespace bindgen
