// Normalizes the public source prop into the record shape the native views
// expect. String sources become `{ uri }`.
export function toNativeSource(source) {
    return typeof source === 'string' ? { uri: source } : source;
}
