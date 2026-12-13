#import list_type;
#import permutation;
bool_type := @{ false:*; true:*; };
tag := @\b:bool_type=>{ off:* bool_type.false; on:* bool_type.true; };
use := \a_type:@=>\item:tag bool_type.false=>item
	@(b self=>permutation a_type (list_type a_type).nil (list_type a_type).nil)
	@off=>(permutation a_type).nil;
use :: (a_type:@)->tag bool_type.false->
	permutation a_type (list_type a_type).nil (list_type a_type).nil;
