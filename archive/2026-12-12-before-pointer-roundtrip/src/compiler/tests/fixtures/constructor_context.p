// Constructor-index context refinement control.
Nat:=@{zero:*;succ:*->*;};
Step:=@\n:Nat=>{step:(k:Nat)->* (Nat.succ k);};
use:=\P:Nat->@=>\f:(k:Nat)->P k->Nat=>\n:Nat=>\q:P n=>\s:Step (Nat.succ n)=>s @(at self=>Nat) @step k=>f k q;
use::(P:Nat->@)->((k:Nat)->P k->Nat)->(n:Nat)->P n->Step (Nat.succ n)->Nat;
main:=use (\n:Nat=>Nat) (\k:Nat=>\x:Nat=>Nat.succ x) Nat.zero (Nat.succ Nat.zero) (Step.step Nat.zero);main::Nat;expected:=Nat.succ (Nat.succ Nat.zero);
