// Synthetic generator fixture. This is not an Android platform API.
package jl.fixture;

import jl.fixture.Packet;
import jl.fixture.PayloadChoice;

interface IExercise {
    int compare(int left, int right) = 0;
    @nullable String describe(in @nullable Packet request) = 3;
    void exchange(in Packet input, out Packet output, inout Packet state) = 7;
    PayloadChoice select(in PayloadChoice choice) = 9;
    oneway void notifySamples(in @nullable int[] samples) = 12;
}
