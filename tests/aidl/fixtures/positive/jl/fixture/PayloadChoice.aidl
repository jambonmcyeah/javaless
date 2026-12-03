// Synthetic generator fixture. This is not an Android platform API.
package jl.fixture;

import jl.fixture.Packet;

union PayloadChoice {
    int number;
    @nullable String text;
    Packet packet;
}
