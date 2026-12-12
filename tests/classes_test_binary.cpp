// Copyright 2026 ETF2L Contributors, davenonymous
//
// A shared library with a small class hierarchy, for the tests that read
// vtables from a Linux binary: a virtual destructor, overloads that are
// declared apart, and a class with two bases that overrides a function of
// the second.

struct Base {
	virtual ~Base();
	virtual int First();
	virtual int Over(int value);
	virtual int Middle();
	virtual int Over(float value);
	virtual int Last();
	int base_member = 1;
};

struct Other {
	virtual int Second();
	virtual ~Other();
	int other_member = 2;
};

struct Derived : Base, Other {
	~Derived() override;
	int First() override;
	int Second() override;
	virtual int Extra();
};

Base::~Base() { base_member = 0; }
int Base::First() { return 11; }
int Base::Over(int value) { return value + 12; }
int Base::Middle() { return 13; }
int Base::Over(float value) { return static_cast<int>(value) + 14; }
int Base::Last() { return 15; }

int Other::Second() { return 21; }
Other::~Other() { other_member = 0; }

Derived::~Derived() { base_member = 3; }
int Derived::First() { return 31; }
int Derived::Second() { return 32; }
int Derived::Extra() { return 33; }

// Keeps the classes in use.
int gdr_test_classes() {
	Derived derived;
	Base base;
	Other other;
	return derived.First() + base.Over(1) + other.Second();
}
