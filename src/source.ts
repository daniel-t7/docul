export type PdfSource =
  | string
  | {
      uri?: string;
      data?: string;
      headers?: Record<string, string>;
      password?: string;
    };

export type NativePdfSource = Exclude<PdfSource, string>;

// Normalizes the public source prop into the record shape the native views
// expect. String sources become `{ uri }`.
export function toNativeSource(source: PdfSource): NativePdfSource {
  return typeof source === 'string' ? { uri: source } : source;
}
