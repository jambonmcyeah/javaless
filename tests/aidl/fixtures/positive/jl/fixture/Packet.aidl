// Synthetic generator fixture. This is not an Android platform API.
package jl.fixture;

import jl.fixture.Mode;

parcelable Packet {
    int generation = 0;
    long timestamp = 0;
    boolean enabled = false;
    float magnitude = 0.0f;
    double precision = 0.0;
    @nullable String label;
    @nullable int[] samples;
    @nullable byte[] payload;
    Mode mode = Mode.IDLE;
}
