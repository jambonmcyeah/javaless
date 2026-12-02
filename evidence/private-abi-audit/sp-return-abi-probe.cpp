struct SpReturn { void* pointer; ~SpReturn() {} };
extern "C" void* callDefault(SpReturn (*function)()) {
    SpReturn value = function();
    return value.pointer;
}
