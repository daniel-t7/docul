import { jsx as _jsx } from "react/jsx-runtime";
import { requireNativeViewManager } from 'expo-modules-core';
import { toNativeSource } from './source';
const NativePdfThumbnail = requireNativeViewManager('Docul', 'DoculThumbnailView');
export function PdfThumbnail({ source, ...props }) {
    return _jsx(NativePdfThumbnail, { ...props, source: toNativeSource(source) });
}
