// The first strict-size proof has different endpoints from the lower size.
#import Nat;
#import LT;
#import SizedList;
#import Partition;
bad := (Partition Nat Nat.zero).parts
	Nat.zero (SizedList Nat).nil Nat.zero (SizedList Nat).nil
	(LT.step (Nat.succ Nat.zero)) (LT.step Nat.zero);
