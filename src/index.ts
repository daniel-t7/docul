import { PdfView } from './PdfView';
import { PdfThumbnail } from './PdfThumbnail';

// Named exports are the canonical API:
//   import { PdfView, PdfThumbnail } from 'docul';
export { PdfView, PdfThumbnail };

export type {
  PdfSource,
  PdfViewProps,
  PdfLoadEvent,
  PdfPageChangeEvent,
  PdfErrorEvent,
} from './PdfView';
export type { PdfThumbnailProps } from './PdfThumbnail';

// Default export for consumers that prefer
//   import Docul from 'docul';
const Docul = {
  PdfView,
  PdfThumbnail,
};

export default Docul;
