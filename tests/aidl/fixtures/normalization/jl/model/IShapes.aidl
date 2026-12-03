// Project-authored normalization fixture; not an Android platform API.
package jl.model;

import jl.model.Shape;
import jl.model.Outer.Token;
import jl.model.Box;

@Descriptor(value="jl.model.compat.IShapes")
interface IShapes {
    @nullable Shape.Inner inspect(in Shape.Inner input, Shape.Mode mode,
                                 in List<Shape.Inner> values) = 2;
    void fill(out @nullable int[] samples, out int[2] fixedValues,
              inout @nullable String[] names) = 8;
    oneway void notify(in Token token) = 14;
    List<String> names(in Map<String, Shape.Inner> values) = 18;
    void boxed(in Box<Shape.Inner> value) = 20;
    void boxedScalars(in Box<int> number, in Box<Shape.Mode> mode) = 21;
}
