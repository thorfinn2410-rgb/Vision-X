import { useEffect, useRef } from 'react';
import { drawPage, OLED_HEIGHT, OLED_WIDTH, PAGE_BYTES } from '../oled/bitmap';

/** Pixel-exact preview of packed image pages: what the panel lights. */
export function BitmapPreview({ bytes, pageCount, scale = 2 }: { bytes: Uint8Array; pageCount: number; scale?: number }) {
  return (
    <div className="oled-pages">
      {Array.from({ length: pageCount }, (_, p) => (
        <figure key={p} className="oled-frame">
          <PageCanvas page={bytes.subarray(p * PAGE_BYTES, (p + 1) * PAGE_BYTES)} scale={scale} label={`Image page ${p + 1} of ${pageCount}`} />
          <figcaption>
            {p + 1}/{pageCount}
          </figcaption>
        </figure>
      ))}
    </div>
  );
}

function PageCanvas({ page, scale, label }: { page: Uint8Array; scale: number; label: string }) {
  const ref = useRef<HTMLCanvasElement>(null);
  useEffect(() => {
    const ctx = ref.current?.getContext('2d');
    if (ctx) drawPage(ctx, page, scale);
  }, [page, scale]);
  return <canvas ref={ref} width={OLED_WIDTH * scale} height={OLED_HEIGHT * scale} role="img" aria-label={label} />;
}

/** Layout preview of device text: 21 x 4 characters per screen, in the device's line breaks. */
export function TextScreens({ screens }: { screens: string[][] }) {
  return (
    <div className="oled-pages">
      {screens.map((lines, i) => (
        <figure key={i} className="oled-frame">
          <pre className="oled-text" aria-label={`Screen ${i + 1} of ${screens.length}`}>
            {lines.map((l) => l.padEnd(21, ' ')).join('\n')}
          </pre>
          <figcaption>
            {i + 1}/{screens.length}
          </figcaption>
        </figure>
      ))}
    </div>
  );
}
