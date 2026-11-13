import { PdfView } from './PdfView';
import { PdfThumbnail } from './PdfThumbnail';
// Named exports are the canonical API:
//   import { PdfView, PdfThumbnail } from 'docul';
export { PdfView, PdfThumbnail };
// Default export for consumers that prefer
//   import Docul from 'docul';
const Docul = {
    PdfView,
    PdfThumbnail,
};
export default Docul;
