Bool:=@{false:*;true:*;};
Nat:=@{zero:*;succ:*->*;};
Void:=@{};
Unit:=@{unit:*;};
Edge:=\lower:Bool=>\upper:Bool=>upper @false=>Void @true=>(lower @false=>Unit @true=>Void);
Acc:=\A:@=>\R:A->A->@=>@\x:A=>{acc:(z:A)->((y:A)->R y z->* y)->* z;};
base:=(Acc Bool Edge).acc Bool.false &(\y:Bool=>\e:Edge y Bool.false=>e @(self=>Acc Bool Edge y));
top:=(Acc Bool Edge).acc Bool.true &(\y:Bool=>y @(at=>Edge at Bool.true->Acc Bool Edge at)
	@false=>(\u:Unit=>base)
	@true=>(\e:Void=>e @(self=>Acc Bool Edge Bool.true)));
count:=\x:Bool=>\a:Acc Bool Edge x=>a @(at self=>Nat) @acc z down=>
	(z @(at=>((y:Bool)->Edge y at->Acc Bool Edge y)->((y:Bool)->Edge y at->Nat)->Nat)
	@false=>(\d:(y:Bool)->Edge y Bool.false->Acc Bool Edge y=>\ih:(y:Bool)->Edge y Bool.false->Nat=>Nat.zero)
	@true=>(\d:(y:Bool)->Edge y Bool.true->Acc Bool Edge y=>\ih:(y:Bool)->Edge y Bool.true->Nat=>Nat.succ (ih Bool.false Unit.unit))) down &*down;
main:=count Bool.true top;
main::Nat;
expected:=Nat.succ Nat.zero;
