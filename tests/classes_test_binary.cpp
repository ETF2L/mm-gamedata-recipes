// Copyright 2026 ETF2L Contributors, davenonymous
//
// A shared library with a small class hierarchy, for the tests that read
// vtables from a Linux binary: a virtual destructor, overloads that are
// declared apart, and a class with two bases that overrides a function of
// the second; classes laid out like CBaseClient and CGameClient; a base
// held twice and a virtual base; a class whose override of a second base's
// function has the same index in its primary vtable and in that base's.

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

// Like CBaseClient: a listener first, then an interface with a base of its
// own, which starts at the same place; the client overrides the
// interface's pure Slot. Like CGameClient: a class derived from it that
// overrides a function of the interface's base.
struct Handler {
	virtual ~Handler();
	virtual int Start();
};

struct Interface : Handler {
	virtual int Slot() = 0;
};

struct Listener {
	virtual ~Listener();
	virtual int Fire();
	virtual int Heard();
};

struct Client : Listener, Interface {
	int Fire() override;
	int Slot() override;
	int client_member = 4;
};

struct GameClient : Client {
	int Start() override;
};

Handler::~Handler() = default;
int Handler::Start() { return 41; }
Listener::~Listener() = default;
int Listener::Fire() { return 42; }
int Listener::Heard() { return 43; }
int Client::Fire() { return 44; }
int Client::Slot() { return 45; }
int GameClient::Start() { return 46; }

// Listener twice, at two places, and once as a virtual base.
struct Left : Listener {
	int Fire() override;
};

struct Right : Listener {
	int Fire() override;
};

struct Twice : Left, Right {
	int Fire() override;
};

struct Shared : virtual Listener {
	int Fire() override;
};

int Left::Fire() { return 51; }
int Right::Fire() { return 52; }
int Twice::Fire() { return 53; }
int Shared::Fire() { return 54; }

// Mirror's primary vtable and its Interface part both have ~, ~, Start,
// Slot: GCC gives the overrides of Interface's functions slots in the
// primary vtable in the order Mirror declares them.
struct Plain {
	virtual ~Plain();
};

struct Mirror : Plain, Interface {
	int Start() override;
	int Slot() override;
};

Plain::~Plain() = default;
int Mirror::Start() { return 61; }
int Mirror::Slot() { return 62; }

// Keeps the classes in use.
int gdr_test_classes() {
	Derived derived;
	Base base;
	Other other;
	GameClient client;
	Twice twice;
	Shared shared;
	Mirror mirror;
	return derived.First() + base.Over(1) + other.Second() + client.Slot() + twice.Fire() + shared.Fire() +
	       mirror.Slot();
}
