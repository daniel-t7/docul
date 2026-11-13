import { PdfView } from './PdfView';
import { PdfThumbnail } from './PdfThumbnail';
export { PdfView, PdfThumbnail };
export type { PdfSource, PdfViewProps, PdfLoadEvent, PdfPageChangeEvent, PdfErrorEvent, } from './PdfView';
export type { PdfThumbnailProps } from './PdfThumbnail';
declare const Docul: {
    PdfView: typeof PdfView;
    PdfThumbnail: typeof PdfThumbnail;
};
export default Docul;
