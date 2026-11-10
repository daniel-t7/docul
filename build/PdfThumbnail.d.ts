import type { StyleProp, ViewStyle } from 'react-native';
import { PdfErrorEvent, PdfLoadEvent, PdfSource } from './PdfView';
export type PdfThumbnailProps = {
    source: PdfSource;
    page: number;
    style?: StyleProp<ViewStyle>;
    onLoadComplete?: (event: PdfLoadEvent) => void;
    onError?: (event: PdfErrorEvent) => void;
};
export declare function PdfThumbnail({ source, ...props }: PdfThumbnailProps): import("react").JSX.Element;
