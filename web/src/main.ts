import './style.css';
import { subscribe } from './data';
import { setLang } from './i18n';
import { render } from './render';
import type { DashboardState, Lang } from './types';

let state: DashboardState | null = null;

document.querySelectorAll<HTMLButtonElement>('[data-lang]').forEach((button) => {
  button.addEventListener('click', () => {
    setLang(button.dataset.lang as Lang);
    render(state);
  });
});

render(null); // static text first, data fills in when it arrives
subscribe((next) => {
  state = next;
  render(state);
});
