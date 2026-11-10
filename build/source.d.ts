export type PdfSource = string | {
    uri?: string;
    data?: string;
    headers?: Record<string, string>;
    password?: string;
};
export type NativePdfSource = Exclude<PdfSource, string>;
export declare function toNativeSource(source: PdfSource): NativePdfSource;
