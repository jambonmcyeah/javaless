// Deliberately invalid: AIDL primitive scalars cannot be nullable.
package jl.fixture.invalid;

interface INullablePrimitive {
    void accept(@nullable int value);
}
