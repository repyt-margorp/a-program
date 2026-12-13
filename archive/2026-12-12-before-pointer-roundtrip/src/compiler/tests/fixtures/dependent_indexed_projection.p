// Original SizedAll projection shapes: both motive and nil branch are omitted.
Nat := @{zero:*;succ:*->*;};
SizedList := \A:@ => @\n:Nat => {
	nil:* Nat.zero;
	cons:(k:Nat)->A->* k->* (Nat.succ k);
};
SizedAll := \A:@ => \P:A->@ => @\n:Nat => @\xs:SizedList A n => {
	nil:* Nat.zero (SizedList A).nil;
	cons:(k:Nat)->(h:A)->(t:SizedList A k)->P h->* k t->
		* (Nat.succ k) ((SizedList A).cons k h t);
};
head := \A:@ => \P:A->@ => \n:Nat => \h:A => \t:SizedList A n =>
	\p:SizedAll A P (Nat.succ n) ((SizedList A).cons n h t) =>
	p @cons k x xs ph pt => ph;
head :: (A:@)->(P:A->@)->(n:Nat)->(h:A)->(t:SizedList A n)->
	SizedAll A P (Nat.succ n) ((SizedList A).cons n h t)->P h;
tail := \A:@ => \P:A->@ => \n:Nat => \h:A => \t:SizedList A n =>
	\p:SizedAll A P (Nat.succ n) ((SizedList A).cons n h t) =>
	p @cons k x xs ph pt => pt;
tail :: (A:@)->(P:A->@)->(n:Nat)->(h:A)->(t:SizedList A n)->
	SizedAll A P (Nat.succ n) ((SizedList A).cons n h t)->SizedAll A P n t;
predicate := \n:Nat => Nat;
rest := (SizedList Nat).cons Nat.zero Nat.zero (SizedList Nat).nil;
rest_proof := (SizedAll Nat (&predicate)).cons Nat.zero Nat.zero (SizedList Nat).nil
	Nat.zero (SizedAll Nat (&predicate)).nil;
evidence := (SizedAll Nat (&predicate)).cons (Nat.succ Nat.zero) Nat.zero rest
	(Nat.succ Nat.zero) rest_proof;
main := head Nat (&predicate) (Nat.succ Nat.zero) Nat.zero rest evidence;
main :: Nat;
expected := Nat.succ Nat.zero;
wrong := Nat.zero;
tail_result := tail Nat (&predicate) (Nat.succ Nat.zero) Nat.zero rest evidence;
tail_expected := rest_proof;
