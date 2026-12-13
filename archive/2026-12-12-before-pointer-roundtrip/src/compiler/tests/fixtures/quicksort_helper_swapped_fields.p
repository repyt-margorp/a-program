// Both size witnesses are valid; each list is supplied at the opposite size.
#import Nat;
#import LT;
#import SizedList;
#import Partition;
bad := (Partition Nat (Nat.succ Nat.zero)).parts
	(Nat.succ Nat.zero) (SizedList Nat).nil
	Nat.zero ((SizedList Nat).cons Nat.zero Nat.zero (SizedList Nat).nil)
	(LT.step (Nat.succ Nat.zero))
	(LT.weakenRight Nat.zero (Nat.succ Nat.zero) (LT.step Nat.zero));
