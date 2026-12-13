list_type := \a_type:@=>@{ nil:*; cons:a_type->*->*; };
indexed := @\a_type:@=>{ make:(b_type:@)->* b_type; };
use := \a_type:@=>\item:indexed a_type=>item
	@(b_type self=>(xs:list_type b_type)->list_type b_type)
	@make b_type=>(\xs:list_type b_type=>xs);
use :: (a_type:@)->indexed a_type->(xs:list_type a_type)->list_type a_type;
