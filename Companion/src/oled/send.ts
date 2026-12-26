// Sends text to the OLED the way the glasses can show it best:
// - as text (POST /api/display) when the device font has every character,
// - otherwise as image pages drawn with this computer's fonts
//   (POST /api/display/bitmap).

import { LIMITS, textScreens } from '../api/types';
import { truncateUtf8 } from '../lib/format';
import type { ConnectionManager } from '../transport/ConnectionManager';
import { renderTextPages } from './bitmap';
import { deviceCanRender, layoutDeviceText } from './deviceText';

export type OledMode = 'auto' | 'text' | 'image';

export interface OledSendResult {
  mode: 'text' | 'image';
  /** Screens shown: text screens (max(pages, 1)) or image pages. */
  pages: number;
  /** Part of the text could not be shown (length limits). */
  truncated: boolean;
}

export function chooseMode(text: string, mode: OledMode): 'text' | 'image' {
  if (mode !== 'auto') return mode;
  return deviceCanRender(text) ? 'text' : 'image';
}

export async function sendToOled(manager: ConnectionManager, text: string, durationMs: number, mode: OledMode = 'auto'): Promise<OledSendResult> {
  // Image pages need Wi-Fi; over Bluetooth text goes in the device font.
  const overBle = manager.getState().transport === 'ble';
  if (overBle || chooseMode(text, mode) === 'text') {
    const { text: fitted, cut } = truncateUtf8(text, LIMITS.displayTextBytes);
    const result = await manager.showText(fitted, durationMs);
    return { mode: 'text', pages: textScreens(result), truncated: cut || result.truncatedOnDisplay || layoutDeviceText(fitted).truncated };
  }
  const rendered = renderTextPages(text);
  const result = await manager.showBitmap(rendered.bytes, rendered.pageCount, durationMs);
  return { mode: 'image', pages: result.pages, truncated: rendered.truncated };
}
