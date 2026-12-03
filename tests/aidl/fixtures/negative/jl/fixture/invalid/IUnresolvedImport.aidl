// Deliberately invalid: the imported type does not exist in this fixture root.
package jl.fixture.invalid;

import jl.fixture.missing.Absent;

interface IUnresolvedImport {
    void accept(in Absent value);
}
