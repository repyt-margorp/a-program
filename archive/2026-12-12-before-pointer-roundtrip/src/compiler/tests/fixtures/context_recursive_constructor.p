/* Constructor-index recursion with an ordinary type-code motive. */
Nat:=@{zero:*;
succ:*->*;};
D:=@\n:Nat=>{leaf:(k:Nat)->* (Nat.succ k);
more:(k:Nat)->* (Nat.succ k)->* (Nat.succ k);};
use:=\P:Nat->@=>\f:(k:Nat)->P k->Nat=>\n:Nat=>\q:P n=>\d:D (Nat.succ n)=>d @(at self=>Nat) @leaf k=>f k q @more k child=>*child;
use::(P:Nat->@)->((k:Nat)->P k->Nat)->(n:Nat)->P n->D (Nat.succ n)->Nat;
result:=use (\n:Nat=>Nat) (\n:Nat=>\x:Nat=>Nat.succ x) Nat.zero Nat.zero (D.more Nat.zero (D.leaf Nat.zero));
expected:=Nat.succ Nat.zero;
