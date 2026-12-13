// Constructor-index context refinement control.
Nat:=@{zero:*;succ:*->*;};
Step:=@\n:Nat=>{step:(k:Nat)->* (Nat.succ k);};
use:=\P:Nat->@=>\f:(k:Nat)->P k->Nat=>\n:Nat=>\q:P n=>\s:Step (Nat.succ n)=>(s @(at self=>(at @(value=>@) @zero=>Nat @succ k=>(P k->Nat))) @step k=>&(\q:P k=>f k q)) q;
use::(P:Nat->@)->((k:Nat)->P k->Nat)->(n:Nat)->P n->Step (Nat.succ n)->Nat;
main:=use (\n:Nat=>Nat) (\k:Nat=>\x:Nat=>Nat.succ x) Nat.zero (Nat.succ Nat.zero) (Step.step Nat.zero);main::Nat;expected:=Nat.succ (Nat.succ Nat.zero);
