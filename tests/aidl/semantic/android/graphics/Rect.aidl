// Project-authored semantic projection of Android Rect's public integer fields.
// This declares C API values only. Device DEX establishes Parcel framing/order.
// Exact reference identities and evidence limits are in ../../rect-projection.json.
package android.graphics;
parcelable Rect {
    int left;
    int top;
    int right;
    int bottom;
}
