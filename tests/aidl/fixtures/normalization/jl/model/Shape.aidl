// Project-authored normalization fixture; not an Android platform API.
package jl.model;

parcelable Shape {
    const int MAGIC = (1 << 4) | 3;
    const String LABEL = "value\\path";
    int generation = MAGIC;
    float tiny = 0.0000001f;
    int[2][2] matrix = {{1, 2}, {3, 4}};

    @Backing(type="byte")
    enum Mode {
        NEGATIVE = -1,
        READY = 7,
    }

    parcelable Inner {
        @nullable String label;
        Mode mode = Mode.READY;
    }
}
