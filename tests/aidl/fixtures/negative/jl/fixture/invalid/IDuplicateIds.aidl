// Deliberately invalid: distinct methods share the same explicit transaction ID.
package jl.fixture.invalid;

interface IDuplicateIds {
    void first() = 4;
    void second() = 4;
}
