// <ournotes-places>: where a page goes, a library or one of its collections, chosen in a tree.
// The field shows the one chosen and what it is in; a click opens the tree under it. An arrow
// opens and closes a collection, its name chooses it. Words typed over the tree find
// collections by name. What was opened stays so, the next time too.
'use strict';

class OurNotesPlaces extends HTMLElement {
  #places = [];         // {id, name, parents: [index], children: whether there are any}
  #value = '';
  #open = new Set();    // the ids whose collections are shown
  #at = -1;             // the row the keys are at
  #rows = [];           // the indexes shown now
  static #kept = 'opened';

  connectedCallback() {
    if (this.field) return;
    this.innerHTML = `
      <button type="button" class="place" aria-haspopup="tree" aria-expanded="false">
        <span class="in"></span><span class="name"></span><span class="arrow"></span>
      </button>
      <div class="tree" hidden>
        <input type="search" placeholder="Find a collection" autocomplete="off" spellcheck="false"
               role="combobox" aria-label="Find a collection" aria-controls="places-rows" aria-expanded="true">
        <ul id="places-rows" role="tree"></ul>
      </div>`;
    this.field = this.querySelector('.place');
    this.tree = this.querySelector('.tree');
    this.find = this.querySelector('input');
    this.list = this.querySelector('ul');
    try {
      this.#open = new Set(JSON.parse(localStorage.getItem(OurNotesPlaces.#kept) || '[]'));
    } catch (e) {
      // (nothing kept, or not by this)
    }
    this.field.addEventListener('click', () => this.toggle());
    this.field.addEventListener('keydown', (e) => {
      if (e.key !== 'ArrowDown') return;
      e.preventDefault();
      this.toggle(true);
    });
    this.find.addEventListener('input', () => this.#draw(true));
    this.find.addEventListener('keydown', (e) => this.#key(e));
    this.list.addEventListener('mousedown', (e) => e.preventDefault());  // (the words keep the keys)
    this.list.addEventListener('click', (e) => {
      const row = e.target.closest('li');
      if (!row) return;
      const i = Number(row.dataset.i);
      if (e.target.closest('.opener') && this.#places[i].children) this.#turn(i);
      else this.#choose(i);
    });
  }

  // What OurNotes answers: [{id, name, depth}], each followed by what is in it
  set places(list) {
    const above = [];  // the ones it is in, by their index
    this.#places = list.map((p, i) => {
      above.length = Math.min(above.length, p.depth);
      const place = {id: p.id, name: p.name, parents: [...above], children: false};
      above.push(i);
      return place;
    });
    for (const p of this.#places) if (p.parents.length) this.#places[p.parents[p.parents.length - 1]].children = true;
    this.#show();
  }
  get value() { return this.#value; }
  set value(id) {
    this.#value = id;
    this.#show();
  }
  get disabled() { return this.field.disabled; }
  set disabled(on) {
    this.field.disabled = on;
    if (on) this.toggle(false);
  }

  toggle(open = this.tree.hidden) {
    if (open === !this.tree.hidden || (open && this.field.disabled)) return;
    this.tree.hidden = !open;
    this.field.setAttribute('aria-expanded', String(open));
    if (!open) return;
    this.find.value = '';
    this.#at = -1;  // (at the one chosen)
    this.#draw(false);
    this.find.focus();
  }

  #index() { return this.#places.findIndex((p) => p.id === this.#value); }

  #show() {
    const p = this.#places[this.#index()];
    this.querySelector('.name').textContent = p ? p.name : '';
    this.querySelector('.in').textContent = p ? p.parents.map((i) => this.#places[i].name + ' › ').join('') : '';
    this.field.title = p ? [...p.parents.map((i) => this.#places[i].name), p.name].join(' › ') : '';
    if (!this.tree.hidden) this.#draw(false);
  }

  // `found`: the words typed changed, the first that has them is the one Enter takes
  #draw(found) {
    const words = this.find.value.trim().toLocaleLowerCase();
    const has = (p) => p.name.toLocaleLowerCase().includes(words);
    const chosen = this.#index();
    const around = new Set(chosen < 0 ? [] : this.#places[chosen].parents);  // (what the chosen one is in is open)
    const shown = new Set();
    this.#places.forEach((p, i) => {
      if (words ? has(p) : p.parents.every((j) => !this.#places[j].parents.length || this.#isOpen(j, around))) {
        shown.add(i);
        if (words) p.parents.forEach((j) => shown.add(j));
      }
    });
    this.#rows = [...shown].sort((a, b) => a - b);
    this.list.textContent = '';
    for (const i of this.#rows) {
      const p = this.#places[i], row = document.createElement('li');
      const open = words !== '' || !p.parents.length || this.#isOpen(i, around);
      row.dataset.i = i;
      row.id = 'place-' + i;
      row.style.setProperty('--depth', p.parents.length);
      row.setAttribute('role', 'treeitem');
      row.setAttribute('aria-level', p.parents.length + 1);
      row.setAttribute('aria-selected', String(i === chosen));
      if (p.children) row.setAttribute('aria-expanded', String(open));
      row.classList.toggle('dim', words !== '' && !has(p));
      const opener = document.createElement('span');
      opener.className = 'opener';  // (a library is always open)
      if (p.children && p.parents.length && !words) opener.classList.add(open ? 'open' : 'closed');
      const name = document.createElement('span');
      name.className = 'name';
      name.textContent = p.name;
      row.append(opener, name);
      this.list.append(row);
    }
    if (!this.#rows.length) {
      const none = document.createElement('p');
      none.className = 'none';
      none.textContent = 'No collection of that name';
      this.list.append(none);
    }
    const first = this.#rows.find((i) => has(this.#places[i]));
    this.#go(found && words && first !== undefined ? first : this.#rows.includes(this.#at) && !found ? this.#at
             : this.#rows.includes(chosen) ? chosen : this.#rows.length ? this.#rows[0] : -1);
  }

  #isOpen(i, around) {
    const id = this.#places[i].id;
    return this.#open.has(id) || (around.has(i) && !this.#open.has('-' + id));  // ("-": closed by hand)
  }

  #turn(i, open) {
    const chosen = this.#index(), around = new Set(chosen < 0 ? [] : this.#places[chosen].parents);
    const id = this.#places[i].id, was = this.#isOpen(i, around);
    if (open === was || this.find.value.trim() || !this.#places[i].parents.length) return;
    this.#open.delete(id);
    this.#open.delete('-' + id);
    if (!was) this.#open.add(id);
    else if (around.has(i)) this.#open.add('-' + id);
    // (what is closed for the sake of this one chosen is not kept)
    localStorage.setItem(OurNotesPlaces.#kept, JSON.stringify([...this.#open].filter((k) => !k.startsWith('-'))));
    this.#at = i;
    this.#draw(false);
  }

  #go(i) {
    this.#at = i;
    for (const row of this.list.children) row.classList.toggle('at', Number(row.dataset.i) === i);
    const row = i < 0 ? null : this.list.querySelector('.at');
    if (row) {
      row.scrollIntoView({block: 'nearest'});
      this.find.setAttribute('aria-activedescendant', row.id);
    } else {
      this.find.removeAttribute('aria-activedescendant');
    }
  }

  #choose(i) {
    this.#value = this.#places[i].id;
    this.toggle(false);
    this.#show();
    this.dispatchEvent(new Event('change', {bubbles: true}));
  }

  #key(e) {
    const n = this.#rows.indexOf(this.#at), p = this.#places[this.#at];
    const words = this.find.value !== '';
    if (e.key === 'ArrowDown' && n < this.#rows.length - 1) this.#go(this.#rows[n + 1]);
    else if (e.key === 'ArrowUp' && n > 0) this.#go(this.#rows[n - 1]);
    else if (e.key === 'ArrowRight' && !words && p && p.children) {
      if (this.list.querySelector('.at').getAttribute('aria-expanded') === 'true') this.#go(this.#rows[n + 1]);
      else this.#turn(this.#at, true);
    } else if (e.key === 'ArrowLeft' && !words && p) {
      if (p.children && p.parents.length && this.list.querySelector('.at').getAttribute('aria-expanded') === 'true') this.#turn(this.#at, false);
      else if (p.parents.length) this.#go(p.parents[p.parents.length - 1]);
    } else if (e.key === 'Enter' && p) this.#choose(this.#at);
    else if (e.key === 'Escape') {  // (the tree, not the popup)
      this.toggle(false);
      this.field.focus();
    } else if (e.key === 'Tab') {
      this.toggle(false);
      return;
    } else if (!['ArrowDown', 'ArrowUp'].includes(e.key)) return;
    e.preventDefault();
    e.stopPropagation();
  }
}
customElements.define('ournotes-places', OurNotesPlaces);
