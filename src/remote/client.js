'use strict';
const el = id => document.getElementById(id);
const draft = el('draft'), log = el('log'), scrollBox = el('scroll');
const reason = el('reason');
let cursor = {}, state, commands = [], timer, stopped = false, sending = false;
let request = 0, controlsKey = '', choicesKey = '', pendingCommand, heldDraft, reasonRow;
const showError = msg => { el('error').textContent = msg; };
const latest = () => { scrollBox.scrollTop = scrollBox.scrollHeight; };
const following = () => scrollBox.scrollHeight - scrollBox.scrollTop - scrollBox.clientHeight < 60;
scrollBox.onscroll = () => { el('latest').hidden = following(); };
el('latest').onclick = latest;

function button(parent, label, click, active=false) {
  const b = document.createElement('button');
  b.textContent = label;
  b.onclick = click;
  if (active) b.className = 'current';
  parent.append(b);
  return b;
}

function chunk(item) {
  let pre;
  if (item.append) pre = log.lastChild.lastChild;
  else {
    const block = document.createElement('article');
    block.className = item.kind;
    if (!['Info','Output','Success','Failure','Diff','Tool'].includes(item.kind)) {
      const label = document.createElement('b');
      label.textContent = item.kind === 'SentFromQueue' ? 'You · Sent from queue' : item.kind;
      block.append(label);
    }
    pre = document.createElement('pre');
    block.append(pre);
    log.append(block);
  }
  if (item.kind === 'Diff') {
    // Split only for colouring. Keep exact text, including final newlines.
    const text = pre.textContent + item.text;
    pre.replaceChildren();
    for (const line of text.split(/(?<=\n)/)) {
      const span = document.createElement('span');
      span.className = line.startsWith('+') ? 'plus' : line.startsWith('-') ? 'minus' : '';
      span.textContent = line;
      pre.append(span);
    }
  } else pre.append(document.createTextNode(item.text));
}

function controls(s) {
  const bar = el('controls'), choices = el('choices');
  const key = JSON.stringify([s.view,s.history,s.busy,s.mode,s.zword,s.web,s.effort,s.canAccept,s.approvalRow,
                              s.view === 'approval' && s.ticket]);
  if (key !== controlsKey) {
    controlsKey = key;
    bar.replaceChildren();
    const add = (name,op) => button(bar,name,()=>act(op));
    reason.hidden = s.approvalRow === undefined;
    if (reasonRow !== s.approvalRow || s.reset) reason.value = '';
    reasonRow = s.approvalRow;
    reason.oninput = null;
    if (s.busy && s.view !== 'approval') add('Stop','cancel');
    if (s.view === 'approval') {
      const decide = (op,fields) => {
        if (state?.ticket === s.ticket) act(op,fields);
      };
      if (!reason.hidden) {
        const approve = button(bar,'Approve once',()=>decide('approve'));
        reason.oninput = () => { approve.disabled = !!reason.value; };
        reason.oninput();
        button(bar,'Deny',()=>decide('deny',{reason:reason.value}));
      }
      button(bar,'Cancel turn',()=>decide('cancel'));
    } else if (s.view === 'chat') {
      if (!s.busy) {
        add(s.mode,'mode');
        add(s.effort || 'Auto','effort');
        button(bar,'Model',()=>act('send',{text:'/models'}));
        button(bar,'Skill',()=>act('send',{text:'/skill'}));
        button(bar,s.web?'Web on':'Web off',()=>act('send',{text:'/web'}),s.web);
        button(bar,s.zword?'Zword on':'Zword off',()=>act('send',{text:'/zword'}));
        button(bar,'History',()=>act('send',{text:'/history'}));
      }
      add('Inspect','inspect');
      button(bar,'Disconnect',()=>{ if(confirm('Turn off remote access for everyone?')) act('off'); });
    } else if (s.view === 'compact') {
      if (!s.busy) {
        if (s.canAccept) add('Accept','accept');
        add('Retry','retry');
        button(bar,'Steer',()=>{
          const text = prompt('What should the new summary preserve?');
          if (text && text.trim()) act('retry',{text});
        });
        add('Close','back');
      }
    } else {
      add('Back','back');
      if (s.view === 'session') {
        button(bar,'Resume',()=>{ if(confirm('Resume this session in the terminal?')) act('resume'); });
        add('Inspect','inspect');
      }
      if (s.history && s.view === 'inspect') { add('Previous','previous'); add('Next','next'); }
    }
  }
  const ck = JSON.stringify([s.view,s.items,s.selection]);
  if (ck !== choicesKey) {
    choicesKey = ck;
    choices.replaceChildren();
    s.items.forEach((label,index)=>button(choices,label,
      ()=>act(s.view === 'history' ? 'open' : 'pick',{index}),index === s.selection));
    if (s.view === 'history' && !s.items.length) choices.textContent = 'No recorded sessions yet.';
  }
  log.hidden = s.view === 'picker';
  const setting = s.view === 'approval' || s.view === 'compact';
  el('compose').hidden = s.view !== 'chat' && !setting;
  el('hints').hidden = s.view !== 'chat';
  if (setting !== (heldDraft !== undefined)) {
    const previous = draft.value;
    draft.value = setting ? '' : heldDraft;
    heldDraft = setting ? previous : undefined;
    draft.placeholder = setting ? '/approve [on|off] for later calls' : 'Message or command';
    resize();
  }
  el('staged').textContent = s.staged.map(n=>'['+n+']').join(' ');
  sendLabel(s);
}

function sendLabel(s) {
  el('send').textContent = heldDraft !== undefined || /^\/approve( on| off)?$/.test(draft.value)
    ? 'Apply' : s?.busy ? 'Queue' : 'Send';
}

function render(s) {
  const follow = following();
  if (s.reset) log.replaceChildren();
  for (const part of s.changes) chunk(part);
  const waiting = el('waiting');
  if (s.queueReset) waiting.replaceChildren();
  for (const part of s.queue) {
    if (!part.append) waiting.append(document.createElement('pre'));
    waiting.lastChild.append(document.createTextNode(part.text));
  }
  el('queue').hidden = !waiting.childElementCount;
  el('queueLabel').textContent = s.queueEditing ? 'Queued · Editing in terminal' : 'Queued';
  if (s.queue.length) waiting.scrollTop = waiting.scrollHeight;
  el('model').textContent = s.model;
  el('state').textContent = s.status;
  el('state').className = s.busy ? 'live' : '';
  el('usage').textContent = s.usage;
  el('message').textContent = s.message;
  const preview = el('preview');
  while (preview.children.length > s.preview.length) preview.lastChild.remove();
  s.preview.forEach((part,i)=>{
    if (!preview.children[i]) {
      const line = document.createElement('div');
      line.append(document.createElement('b'),document.createElement('div'));
      preview.append(line);
    }
    const line = preview.children[i];
    if (line.firstChild.textContent !== part.label) line.firstChild.textContent = part.label;
    if (!part.append) line.lastChild.textContent = '';
    if (part.text) line.lastChild.append(document.createTextNode(part.text));
  });
  el('empty').hidden = s.view !== 'chat' || !!log.childElementCount;
  if (s.commands) commands = s.commands;
  controls(s);
  const pending = log.children[s.approvalRow];
  if (pendingCommand !== pending) {
    pendingCommand?.classList.remove('pending');
    pendingCommand = pending;
    pendingCommand?.classList.add('pending');
    pendingCommand?.scrollIntoView({block:'start'});
  }
  if (!pending) {
    if (s.reset && ['history','picker','inspect'].includes(s.view)) scrollBox.scrollTop = 0;
    else if (follow || s.reset) latest();
  }
  cursor = {epoch:s.epoch,row:s.row,offset:s.offset,stream:s.stream,positions:s.preview.map(p=>p.offset),
            queueTicket:s.ticket,queueRow:s.queueRow,queueOffset:s.queueOffset};
  state = s;
  el('send').disabled = sending;
}

async function call(body) {
  const stop = new AbortController();
  const timeout = setTimeout(()=>stop.abort(),10000);
  try {
    const res = await fetch('/remote',{method:'POST',cache:'no-store',credentials:'omit',
      signal:stop.signal,headers:{'Content-Type':'application/json','X-KeebCode':'remote'},
      body:JSON.stringify(body)});
    if (!res.ok) throw Error('Remote unavailable');
    return await res.json();
  } finally { clearTimeout(timeout); }
}

async function poll() {
  if (stopped || sending) return;
  const id = ++request;
  let delay = 750;
  try {
    const s = await call({op:'poll',...cursor});
    if (id !== request) return;
    if (s.off) return closeView();
    render(s);
    delay = s.more ? 0 : s.busy ? 150 : 550;
  } catch {
    if (id !== request) return;
    cursor = {};
    state = null;
    el('state').textContent = 'Disconnected';
    el('send').disabled = true;
    delay = 1800;
  }
  if (id === request) timer = setTimeout(poll,delay);
}

function closeView() {
  stopped = true;
  state = null;
  el('state').textContent = 'Disconnected';
  el('send').disabled = true;
  el('controls').replaceChildren();
}
async function act(op, fields={}, clear=false) {
  if (!state || sending || stopped) return;
  ++request;
  clearTimeout(timer);
  sending = true;
  el('send').disabled = true;
  showError('');
  try {
    const res = await call({op,ticket:state.ticket,...fields});
    if (res.error) showError(res.error);
    else if (res.off || res.quit) return closeView();
    else if (clear && draft.value === fields.text) {
      draft.value = '';
      resize();
    }
  } catch {
    showError('Connection interrupted. Check the terminal before retrying.');
  } finally {
    sending = false;
    state = null;
    poll();
  }
}

function resize() {
  sendLabel(state);
  draft.style.height = 'auto';
  draft.style.height = draft.scrollHeight+2+'px';
  const hints = el('hints');
  hints.replaceChildren();
  if (draft.value.startsWith('/')) {
    for (const name of commands.filter(x=>x.startsWith(draft.value))) {
      button(hints,name,()=>{ draft.value = name; resize(); draft.focus(); });
    }
  }
}
function submit() {
  const text = draft.value;
  if (!text.trim()) return;
  if (['/new','/exit','/quit','/remote'].includes(text) && !confirm('Run '+text+' on the PC?')) return;
  act('send',{text},true);
}
draft.oninput = resize;
draft.onkeydown = e => {
  if (e.key === 'Enter' && !e.shiftKey && !e.isComposing) { e.preventDefault(); submit(); }
};
el('send').onclick = submit;
poll();
