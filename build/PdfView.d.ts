import type { StyleProp, ViewStyle } from 'react-native';
import { PdfSource } from './source';
export type { PdfSource } from './source';
export type PdfLoadEvent = {
    nativeEvent: {
        numberOfPages: number;
    };
};
export type PdfPageChangeEvent = {
    nativeEvent: {
        page: number;
    };
};
export type PdfErrorEvent = {
    nativeEvent: {
        code: number;
        message: string;
    };
};
export type PdfViewProps = {
    source: PdfSource;
    maxZoom?: number;
    style?: StyleProp<ViewStyle>;
    onLoadComplete?: (event: PdfLoadEvent) => void;
    onPageChange?: (event: PdfPageChangeEvent) => void;
    onError?: (event: PdfErrorEvent) => void;
};
export declare function PdfView({ source, ...props }: PdfViewProps): import("react").JSX.Element;
