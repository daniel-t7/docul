import { jsx as _jsx } from "react/jsx-runtime";
import { requireNativeViewManager } from 'expo-modules-core';
import { toNativeSource } from './source';
const NativePdfView = requireNativeViewManager('Docul', 'DoculPdfView');
export function PdfView({ source, ...props }) {
    return _jsx(NativePdfView, { ...props, source: toNativeSource(source) });
}
