// Project-authored wire-metadata and generated-ABI fixture, not an Android API.
package codec.fixture;

@Descriptor(value="codec.fixture.runtime.IArrays")
interface IArrays {
    @Backing(type="int")
    enum Mode { IDLE = 0, RUNNING = 7, }

    parcelable Item {
        int count = 7;
        float ratio = 2.5f;
        double precise = -1.5;
        char code = 'x';
        String label = "hello world";
        Mode mode = Mode.RUNNING;
    }

    void fill(out @nullable int[] samples, out int[2] fixed,
              inout @nullable String[] names);
    List<String> strings(in List<String> values);
    List<Item> items(in List<Item> values);
    void enums(in Mode[] values);
    void matrix(in int[2][3] values);
    int collision(out String[] return_value);
}
