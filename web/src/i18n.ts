import type { Lang, StatusCode } from './types';

const STORAGE_KEY = 'plantLang';

export const TEXT = {
  th: {
    updated: 'อัปเดตล่าสุด', soil: 'ความชื้นดิน', temp: 'อุณหภูมิ', hum: 'ความชื้นอากาศ',
    min: 'ต่ำสุด', avg: 'เฉลี่ย', max: 'สูงสุด',
    inRange: 'อยู่ในช่วงเหมาะสม', below: 'ต่ำกว่าเกณฑ์', above: 'สูงกว่าเกณฑ์',
    chartTitle: 'แนวโน้มย้อนหลัง 7 วัน', lgSoil: 'ความชื้นดิน %', lgTemp: 'อุณหภูมิ °C', lgBand: 'ช่วงดินที่เหมาะสม',
    chartAria: 'กราฟความชื้นดินและอุณหภูมิย้อนหลัง 7 วัน', tipHint: 'แตะหรือเลื่อนบนกราฟเพื่อดูค่า', noData: 'ยังไม่มีข้อมูล',
    tipSoil: 'ดิน', tipTemp: 'อุณหภูมิ', tipHum: 'อากาศ',
    dryTitle: 'อัตราดินแห้งเฉลี่ย', dryUnit: '%/วัน', dryYes: 'คำนวณจากช่วงที่ดินแห้งลง', dryNo: 'ยังไม่มีช่วงที่ดินแห้งลง',
    heatTitle: 'ชั่วโมงร้อนสะสม (เกิน 33 °C)', heatUnit: 'ชม.', heatNote: 'หากเกิน 12 ชม. ต่อสัปดาห์ ระบบจะเตือนให้ย้ายเข้าที่ร่ม',
    guideTitle: 'ความหมายของสีไฟ', thr: 'ช่วงเหมาะสม: ดิน 35–75% · อุณหภูมิ 18–32 °C · ความชื้นอากาศ 40–80% RH',
    locale: 'th-TH-u-ca-gregory',
  },
  en: {
    updated: 'Last updated', soil: 'Soil moisture', temp: 'Temperature', hum: 'Air humidity',
    min: 'Min', avg: 'Avg', max: 'Max',
    inRange: 'In range', below: 'Below', above: 'Above',
    chartTitle: '7-day trend', lgSoil: 'Soil moisture %', lgTemp: 'Temperature °C', lgBand: 'Optimal soil range',
    chartAria: '7-day soil moisture and temperature chart', tipHint: 'Hover or touch the chart to see values', noData: 'No data yet',
    tipSoil: 'Soil', tipTemp: 'Temp', tipHum: 'Humidity',
    dryTitle: 'Avg. soil drying rate', dryUnit: '%/day', dryYes: 'Calculated from periods when the soil was drying', dryNo: 'No drying periods recorded yet',
    heatTitle: 'Heat-stress hours (above 33 °C)', heatUnit: 'h', heatNote: 'Over 12 h per week triggers a move-to-shade alert',
    guideTitle: 'Light meaning', thr: 'Optimal ranges: soil 35–75% · temperature 18–32 °C · air humidity 40–80% RH',
    locale: 'en-GB',
  },
} as const;

export type TextKey = keyof (typeof TEXT)['th'];

interface Status {
  color: string; // matches the KY-016 LED
  name: Record<Lang, string>;
  action: Record<Lang, string>;
  colorName: Record<Lang, string>;
}

/** Indexed by status code 0-4. */
export const STATUSES: Record<StatusCode, Status> = {
  0: { color: '#2fa35b', name: { th: 'ปกติ', en: 'Healthy' }, action: { th: 'ต้นไม้สมบูรณ์ดี ไม่ต้องรดน้ำและไม่ต้องย้ายที่', en: 'All good. No watering or moving needed.' }, colorName: { th: 'เขียว', en: 'Green' } },
  1: { color: '#2b8fd9', name: { th: 'ดินแห้ง', en: 'Needs water' }, action: { th: 'ควรรดน้ำตอนนี้', en: 'Water the plant now.' }, colorName: { th: 'น้ำเงิน', en: 'Blue' } },
  2: { color: '#e0b21a', name: { th: 'ร้อนเกินไป', en: 'Too hot' }, action: { th: 'ควรยกต้นไม้ออกจากแดด เข้าที่ร่ม', en: 'Move the plant out of direct sun into shade.' }, colorName: { th: 'เหลือง', en: 'Yellow' } },
  3: { color: '#d9382f', name: { th: 'วิกฤต: แห้งและร้อน', en: 'Critical: dry and hot' }, action: { th: 'รดน้ำทันที และย้ายออกจากแดดด่วน', en: 'Water now and move out of the sun immediately.' }, colorName: { th: 'แดง (กะพริบ)', en: 'Red (blinking)' } },
  4: { color: '#8e4fc4', name: { th: 'ดินแฉะเกินไป', en: 'Overwatered' }, action: { th: 'งดรดน้ำ และวางในที่อากาศถ่ายเทสะดวก', en: 'Skip watering and move to a well-ventilated spot.' }, colorName: { th: 'ม่วง', en: 'Purple' } },
};

let lang: Lang = loadLang();

function loadLang(): Lang {
  try {
    const saved = localStorage.getItem(STORAGE_KEY);
    if (saved === 'th' || saved === 'en') return saved;
  } catch {
    /* storage unavailable: use default */
  }
  return 'th';
}

export const getLang = () => lang;
export const t = (key: TextKey): string => TEXT[lang][key];

export function setLang(next: Lang) {
  lang = next;
  try {
    localStorage.setItem(STORAGE_KEY, next);
  } catch {
    /* ignore */
  }
}
