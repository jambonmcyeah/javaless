// Synthetic parser fixture. A codec is required before this can be generated.
package jl.fixture;

import jl.fixture.OpaquePayload;

interface IOpaqueCarrier {
    void accept(in OpaquePayload payload);
}
