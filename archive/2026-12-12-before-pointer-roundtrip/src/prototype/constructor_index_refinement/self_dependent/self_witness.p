bool_type := @{ false:*; true:*; };
tag := @\b:bool_type=>{ off:* bool_type.false; on:* bool_type.true; };
f := \x:tag bool_type.false=>x @(b self=>bool_type) @off=>bool_type.false @on=>bool_type.true;
graph := @\x:tag bool_type.false=>@\r:bool_type=>{ off:* tag.off bool_type.false; };
witness := \x:tag bool_type.false=>x @(b self=>graph self (f self)) @off=>graph.off;
witness :: (x:tag bool_type.false)->graph x (f x);
