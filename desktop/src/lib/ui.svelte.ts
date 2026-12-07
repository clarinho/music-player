import type { Icon } from 'lucide-svelte';
import type { Track } from './types';

export interface MenuItem {
  label: string;
  icon?: typeof Icon;
  action?: () => void;
  /** Opens a nested list in place of the current one. */
  items?: () => MenuItem[];
  danger?: boolean;
  disabled?: boolean;
  separator?: boolean;
}

interface MenuState { x: number; y: number; items: MenuItem[]; stack: MenuItem[][]; title?: string }
interface ConfirmState { title: string; body: string; action: string; danger?: boolean; run: () => void | Promise<void> }

class Overlays {
  menu = $state<MenuState | null>(null);
  confirm = $state<ConfirmState | null>(null);
  editing = $state<Track | null>(null);
  visualizerOpen = $state(false);
  /** Element to return focus to when an overlay closes. */
  #returnFocus: HTMLElement | null = null;

  openMenu(event: MouseEvent | { x: number; y: number }, items: MenuItem[]) {
    if ('preventDefault' in event) event.preventDefault();
    this.#returnFocus = document.activeElement as HTMLElement | null;
    const x = 'clientX' in event ? event.clientX : event.x, y = 'clientY' in event ? event.clientY : event.y;
    this.menu = { x, y, items, stack: [] };
  }
  /** Open below/beside the given button. */
  openMenuAt(element: HTMLElement, items: MenuItem[]) {
    const r = element.getBoundingClientRect();
    this.#returnFocus = element;
    this.menu = { x: r.right, y: r.bottom + 4, items, stack: [] };
  }
  closeMenu() {
    this.menu = null;
    this.#returnFocus?.focus?.();
    this.#returnFocus = null;
  }
  ask(state: ConfirmState) { this.#returnFocus = document.activeElement as HTMLElement | null; this.confirm = state; }
  closeConfirm() { this.confirm = null; this.#returnFocus?.focus?.(); this.#returnFocus = null; }
}

export const ui = new Overlays();

/** Keep Tab focus inside an open overlay; returns the cleanup. */
export function trapFocus(node: HTMLElement) {
  const selector = 'button:not(:disabled), input:not(:disabled), select, textarea, [tabindex]:not([tabindex="-1"])';
  const handler = (event: KeyboardEvent) => {
    if (event.key !== 'Tab') return;
    const items = [...node.querySelectorAll<HTMLElement>(selector)].filter(el => el.offsetParent !== null);
    if (!items.length) return;
    const first = items[0], last = items[items.length - 1];
    if (event.shiftKey && document.activeElement === first) { event.preventDefault(); last.focus(); }
    else if (!event.shiftKey && document.activeElement === last) { event.preventDefault(); first.focus(); }
  };
  node.addEventListener('keydown', handler);
  return { destroy: () => node.removeEventListener('keydown', handler) };
}
