// Project-authored normalization fixture; not an Android platform API.
package jl.model;

parcelable Shape {
    const int MAGIC = (1 << 4) | 3;
    const String LABEL = "value path";
    int generation = MAGIC;
    float tiny = 0.0000001f;
    int[2][2] matrix = {{1, 2}, {3, 4}};
    int yes = true;
    const int YES = true;

    @Backing(type="byte")
    enum Mode {
        NEGATIVE = -1,
        READY = 7,
        ENABLED = (1 < 2),
    }

    parcelable Inner {
        @nullable String label;
        Mode mode = Mode.READY;
    }
}
