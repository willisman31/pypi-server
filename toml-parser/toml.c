/*
 * toml.c - a TOML v1.1.0 parser in Dependable C (C89 subset).
 *
 * One pass over the document, building the tree as it goes. The parts:
 *
 *   values       the TomlValue tree, hash index for large tables, freeing
 *   decimal      exact decimal <-> binary floating point conversion, so float
 *                parsing and printing never depend on the C locale
 *   lexing       UTF-8 check, whitespace, comments, keys, strings, numbers,
 *                dates and times
 *   structure    key/value pairs, arrays, inline tables, [table] and
 *                [[array of tables]] headers and the rules on redefinition
 *   public API   parse entry points, accessors, lookup, formatting
 *
 * Recursion: the parser recurses into arrays and inline tables, and freeing
 * recurses into children. Both are bounded because every value records its
 * depth and no value is created deeper than TOML_MAX_DEPTH.
 */
#include <float.h>
#include <math.h>    /* HUGE_VAL only; no function from the math library is used */
#include <stdlib.h>
#include <string.h>

#include "toml.h"

#if FLT_RADIX != 2 || DBL_MANT_DIG > 60
#error "toml.c needs binary floating point with at most 60 mantissa bits"
#endif

#define TOML_TRUE 1
#define TOML_FALSE 0

#define TOML_NOT_FOUND ((size_t)-1)

/* ======================================================================== */
/* values                                                                   */
/* ======================================================================== */

/* One node of the document tree. A single struct with separate fields
 * instead of a union: Dependable C avoids unions for type punning, and the
 * extra bytes per node do not matter for configuration files. */
struct TomlValue{
	TomlType type;
	unsigned int flags;      /* see TOML_FLAG_* */
	unsigned int depth;      /* root is 0; never above TOML_MAX_DEPTH */
	char *string;            /* strings: '\0'-terminated */
	size_t string_length;
	toml_int64 integer;
	double number;
	int boolean;
	TomlDateTime datetime;
	TomlValue **children;    /* arrays and tables */
	char **keys;             /* tables only, '\0'-terminated */
	size_t *key_lengths;
	size_t count;
	size_t capacity;
	size_t *slots;           /* tables: hash index; a slot holds child index + 1 */
	size_t slot_count;       /* 0 or a power of two */
};

/* How a table or array came to exist. TOML forbids defining a table twice,
 * extending inline tables, and mixing [header] and dotted-key definitions;
 * these flags are how the parser tells those cases apart. */
#define TOML_FLAG_DEFINED     1  /* table defined by a [header] or [[header]] */
#define TOML_FLAG_IMPLICIT    2  /* table created as the parent of a header */
#define TOML_FLAG_DOTTED      4  /* table created by a dotted key */
#define TOML_FLAG_INLINE      8  /* inline table or static array: sealed */
#define TOML_FLAG_TABLE_ARRAY 16 /* array created by [[header]] */

/* Tables with at least this many keys get a hash index. */
#define TOML_HASH_MIN 8
#define TOML_HASH_FIRST_SIZE 32

static void toml_datetime_clear(TomlDateTime *datetime)
{
	datetime->year = 0;
	datetime->month = 0;
	datetime->day = 0;
	datetime->hour = 0;
	datetime->minute = 0;
	datetime->second = 0;
	datetime->nanosecond = 0;
	datetime->offset_minutes = 0;
}

static TomlValue *toml_value_new(TomlType type, unsigned int depth)
{
	TomlValue *value;

	value = (TomlValue *)malloc(sizeof(TomlValue));
	if(value == NULL)
		return NULL;
	value->type = type;
	value->flags = 0;
	value->depth = depth;
	value->string = NULL;
	value->string_length = 0;
	value->integer = 0;
	value->number = 0.0;
	value->boolean = 0;
	toml_datetime_clear(&value->datetime);
	value->children = NULL;
	value->keys = NULL;
	value->key_lengths = NULL;
	value->count = 0;
	value->capacity = 0;
	value->slots = NULL;
	value->slot_count = 0;
	return value;
}

/* Recursion depth is bounded by TOML_MAX_DEPTH (see the top of the file). */
static void toml_value_free(TomlValue *value)
{
	size_t i;

	for(i = 0; i < value->count; i++)
	{
		toml_value_free(value->children[i]);
		if(value->keys != NULL)
			free(value->keys[i]);
	}
	free(value->children);
	free(value->keys);
	free(value->key_lengths);
	free(value->slots);
	free(value->string);
	free(value);
}

/* FNV-1a, 32 bits. */
static size_t toml_hash(const char *key, size_t length)
{
	unsigned long hash;
	size_t i;

	hash = 2166136261UL;
	for(i = 0; i < length; i++)
	{
		hash ^= (unsigned long)(unsigned char)key[i];
		hash = (hash * 16777619UL) & 0xFFFFFFFFUL;
	}
	return (size_t)hash;
}

static size_t toml_table_find(const TomlValue *table, const char *key, size_t length)
{
	size_t i, index, mask;

	if(table->slot_count == 0)
	{
		for(i = 0; i < table->count; i++)
			if(table->key_lengths[i] == length && memcmp(table->keys[i], key, length) == 0)
				return i;
		return TOML_NOT_FOUND;
	}
	mask = table->slot_count - 1;
	for(i = toml_hash(key, length) & mask; table->slots[i] != 0; i = (i + 1) & mask)
	{
		index = table->slots[i] - 1;
		if(table->key_lengths[index] == length && memcmp(table->keys[index], key, length) == 0)
			return index;
	}
	return TOML_NOT_FOUND;
}

static void toml_slot_insert(size_t *slots, size_t slot_count, const char *key, size_t length, size_t index)
{
	size_t i, mask;

	mask = slot_count - 1;
	for(i = toml_hash(key, length) & mask; slots[i] != 0; i = (i + 1) & mask)
	{
	}
	slots[i] = index + 1;
}

static int toml_table_rehash(TomlValue *table, size_t slot_count)
{
	size_t *slots;
	size_t i;

	if(slot_count > ((size_t)-1) / sizeof(size_t))
		return TOML_FALSE;
	slots = (size_t *)malloc(slot_count * sizeof(size_t));
	if(slots == NULL)
		return TOML_FALSE;
	for(i = 0; i < slot_count; i++)
		slots[i] = 0;
	for(i = 0; i < table->count; i++)
		toml_slot_insert(slots, slot_count, table->keys[i], table->key_lengths[i], i);
	free(table->slots);
	table->slots = slots;
	table->slot_count = slot_count;
	return TOML_TRUE;
}

/* Makes room for one more child. */
static int toml_reserve(TomlValue *container)
{
	TomlValue **children;
	size_t *lengths;
	size_t capacity;
	char **keys;

	if(container->count < container->capacity)
		return TOML_TRUE;
	capacity = container->capacity == 0 ? 4 : container->capacity * 2;
	if(capacity < container->capacity || capacity > ((size_t)-1) / sizeof(TomlValue *) ||
		capacity > ((size_t)-1) / sizeof(size_t))
		return TOML_FALSE;
	children = (TomlValue **)realloc(container->children, capacity * sizeof(TomlValue *));
	if(children == NULL)
		return TOML_FALSE;
	container->children = children;
	if(container->type == TOML_TYPE_TABLE)
	{
		keys = (char **)realloc(container->keys, capacity * sizeof(char *));
		if(keys == NULL)
			return TOML_FALSE;
		container->keys = keys;
		lengths = (size_t *)realloc(container->key_lengths, capacity * sizeof(size_t));
		if(lengths == NULL)
			return TOML_FALSE;
		container->key_lengths = lengths;
	}
	container->capacity = capacity;
	return TOML_TRUE;
}

/* ======================================================================== */
/* decimal: exact conversion between decimal text and double                */
/* ======================================================================== */

/*
 * A decimal number 0.d[0]d[1]...d[nd-1] * 10^dp held as digit values, after
 * the "simple decimal conversion" in Go's strconv package. Multiplying and
 * dividing it by powers of two is exact (up to TOML_DECIMAL_DIGITS digits,
 * which covers every double; `trunc` records anything dropped beyond that),
 * so a double can be read with correct round-half-to-even rounding and
 * printed as the shortest decimal that reads back to the same double,
 * without strtod() or printf(), whose decimal point follows the C locale.
 */
#define TOML_DECIMAL_DIGITS 800
#define TOML_DECIMAL_SLACK 20       /* a left shift by 60 adds at most 19 digits */
#define TOML_DECIMAL_LIMIT 100000000L /* caps |dp| and exponents so sums fit a 32-bit long */
#define TOML_MAX_SHIFT 60           /* 10 * 2^60 still fits in 64 bits */

/* binary64: value = mantissa * 2^(exponent - TOML_MANT_BITS), with the
 * mantissa below 2^(TOML_MANT_BITS + 1) and exponent >= TOML_EXP_MIN. */
#define TOML_MANT_BITS (DBL_MANT_DIG - 1)
#define TOML_EXP_MIN (DBL_MIN_EXP - 1)
#define TOML_EXP_LIMIT DBL_MAX_EXP

typedef struct{
	unsigned char d[TOML_DECIMAL_DIGITS + TOML_DECIMAL_SLACK];
	int nd;          /* digits in use */
	long dp;         /* decimal point position */
	int trunc;       /* nonzero digits were dropped beyond d[nd - 1] */
}TomlDecimal;

static void toml_decimal_trim(TomlDecimal *a)
{
	while(a->nd > 0 && a->d[a->nd - 1] == 0)
		a->nd--;
	if(a->nd == 0)
		a->dp = 0;
}

static void toml_decimal_assign(TomlDecimal *a, toml_uint64 v)
{
	unsigned char reversed[24];
	int n;

	n = 0;
	while(v > 0)
	{
		reversed[n++] = (unsigned char)(v % 10);
		v /= 10;
	}
	a->nd = 0;
	a->trunc = TOML_FALSE;
	while(n > 0)
		a->d[a->nd++] = reversed[--n];
	a->dp = a->nd;
	toml_decimal_trim(a);
}

/* a /= 2^k, 1 <= k <= TOML_MAX_SHIFT */
static void toml_decimal_right_shift(TomlDecimal *a, unsigned int k)
{
	toml_uint64 n, mask, digit;
	int r, w;

	r = 0;
	w = 0;
	n = 0;
	/* pick up enough leading digits to cover the first shift */
	for(; (n >> k) == 0; r++)
	{
		if(r >= a->nd)
		{
			if(n == 0)
			{
				a->nd = 0;
				return;
			}
			while((n >> k) == 0)
			{
				n = n * 10;
				r++;
			}
			break;
		}
		n = n * 10 + a->d[r];
	}
	a->dp -= r - 1;
	mask = ((toml_uint64)1 << k) - 1;
	/* pick up a digit, put down a digit */
	for(; r < a->nd; r++)
	{
		digit = n >> k;
		n &= mask;
		a->d[w++] = (unsigned char)digit;
		n = n * 10 + a->d[r];
	}
	/* put down the remaining digits */
	while(n > 0)
	{
		digit = n >> k;
		n &= mask;
		if(w < TOML_DECIMAL_DIGITS)
			a->d[w++] = (unsigned char)digit;
		else if(digit > 0)
			a->trunc = TOML_TRUE;
		n = n * 10;
	}
	a->nd = w;
	toml_decimal_trim(a);
}

/* a *= 2^k, 1 <= k <= TOML_MAX_SHIFT. The product is written right to left
 * TOML_DECIMAL_SLACK - 1 places further on, then moved back into place. */
static void toml_decimal_left_shift(TomlDecimal *a, unsigned int k)
{
	toml_uint64 n, quotient;
	int r, w, end, count, i;

	end = a->nd + TOML_DECIMAL_SLACK - 1;
	r = a->nd;
	w = end;
	n = 0;
	while(r > 0)
	{
		r--;
		n += (toml_uint64)a->d[r] << k;
		quotient = n / 10;
		a->d[--w] = (unsigned char)(n - quotient * 10);
		n = quotient;
	}
	while(n > 0)
	{
		quotient = n / 10;
		a->d[--w] = (unsigned char)(n - quotient * 10);
		n = quotient;
	}
	count = end - w;
	a->dp += count - a->nd;
	for(i = 0; i < count; i++)
		a->d[i] = a->d[w + i];
	if(count > TOML_DECIMAL_DIGITS)
	{
		for(i = TOML_DECIMAL_DIGITS; i < count; i++)
			if(a->d[i] != 0)
				a->trunc = TOML_TRUE;
		count = TOML_DECIMAL_DIGITS;
	}
	a->nd = count;
	toml_decimal_trim(a);
}

/* a *= 2^k for any k */
static void toml_decimal_shift(TomlDecimal *a, int k)
{
	if(a->nd == 0)
		return;
	while(k > TOML_MAX_SHIFT)
	{
		toml_decimal_left_shift(a, TOML_MAX_SHIFT);
		k -= TOML_MAX_SHIFT;
	}
	while(k < -TOML_MAX_SHIFT)
	{
		toml_decimal_right_shift(a, TOML_MAX_SHIFT);
		k += TOML_MAX_SHIFT;
	}
	if(k > 0)
		toml_decimal_left_shift(a, (unsigned int)k);
	else if(k < 0)
		toml_decimal_right_shift(a, (unsigned int)-k);
}

/* Should a be rounded up when cut to nd digits? Halfway rounds to even. */
static int toml_decimal_should_round_up(const TomlDecimal *a, int nd)
{
	if(nd < 0 || nd >= a->nd)
		return TOML_FALSE;
	if(a->d[nd] == 5 && nd + 1 == a->nd)
	{
		if(a->trunc)
			return TOML_TRUE;
		return nd > 0 && (a->d[nd - 1] % 2) == 1;
	}
	return a->d[nd] >= 5;
}

static void toml_decimal_round_down(TomlDecimal *a, int nd)
{
	if(nd < 0 || nd >= a->nd)
		return;
	a->nd = nd;
	toml_decimal_trim(a);
}

static void toml_decimal_round_up(TomlDecimal *a, int nd)
{
	int i;

	if(nd < 0 || nd >= a->nd)
		return;
	for(i = nd - 1; i >= 0; i--)
	{
		if(a->d[i] < 9)
		{
			a->d[i]++;
			a->nd = i + 1;
			return;
		}
	}
	/* all nines: becomes 1 with the point one place further right */
	a->d[0] = 1;
	a->nd = 1;
	a->dp++;
}

static void toml_decimal_round(TomlDecimal *a, int nd)
{
	if(toml_decimal_should_round_up(a, nd))
		toml_decimal_round_up(a, nd);
	else
		toml_decimal_round_down(a, nd);
}

/* The integer part, rounded. Only called when it fits in 64 bits. */
static toml_uint64 toml_decimal_rounded_integer(const TomlDecimal *a)
{
	toml_uint64 n;
	long i;

	n = 0;
	for(i = 0; i < a->dp && i < a->nd; i++)
		n = n * 10 + a->d[i];
	for(; i < a->dp; i++)
		n *= 10;
	if(toml_decimal_should_round_up(a, (int)a->dp))
		n++;
	return n;
}

/* mantissa * 2^exponent; exact whenever the result is representable. */
static double toml_scale(toml_uint64 mantissa, int exponent)
{
	double r;

	r = (double)mantissa;
	while(exponent >= 32)
	{
		r *= 4294967296.0;
		exponent -= 32;
	}
	while(exponent <= -32)
	{
		r *= 1.0 / 4294967296.0;
		exponent += 32;
	}
	while(exponent > 0)
	{
		r *= 2.0;
		exponent--;
	}
	while(exponent < 0)
	{
		r *= 0.5;
		exponent++;
	}
	return r;
}

/* Number of bits to shift by to bring dp towards 0, by dp. */
#define TOML_POWERS 9
static const int toml_powers[TOML_POWERS] = {1, 3, 6, 9, 13, 16, 19, 23, 26};

/* Infinity and NaN without the C99 INFINITY and NAN macros. */
static double toml_infinity(void)
{
	return HUGE_VAL;
}

static double toml_nan(void)
{
	double infinity;

	infinity = toml_infinity();
	return infinity - infinity;
}

/* Converts a (destroying it) to the nearest double. As with Python's
 * float() and IEEE 754 rounding, a value too large for a double becomes
 * infinity and one below the smallest subnormal becomes zero. */
static double toml_decimal_to_double(TomlDecimal *a)
{
	toml_uint64 mantissa;
	int exponent, n;

	if(a->nd == 0)
		return 0.0;
	if(a->dp > DBL_MAX_10_EXP + 1)
		return toml_infinity();
	if(a->dp < DBL_MIN_10_EXP - DBL_DIG - 10)
		return 0.0;
	/* scale by powers of two into [0.5, 1) */
	exponent = 0;
	while(a->dp > 0)
	{
		n = a->dp >= TOML_POWERS ? 27 : toml_powers[a->dp];
		toml_decimal_shift(a, -n);
		exponent += n;
	}
	while(a->dp < 0 || (a->dp == 0 && a->d[0] < 5))
	{
		n = -a->dp >= TOML_POWERS ? 27 : toml_powers[-a->dp];
		toml_decimal_shift(a, n);
		exponent -= n;
	}
	/* [0.5, 1) * 2^e is [1, 2) * 2^(e - 1) */
	exponent--;
	if(exponent < TOML_EXP_MIN)
	{
		/* subnormal: fewer mantissa bits */
		n = TOML_EXP_MIN - exponent;
		toml_decimal_shift(a, -n);
		exponent += n;
	}
	if(exponent >= TOML_EXP_LIMIT)
		return toml_infinity();
	toml_decimal_shift(a, TOML_MANT_BITS + 1);
	mantissa = toml_decimal_rounded_integer(a);
	if(mantissa == (toml_uint64)2 << TOML_MANT_BITS)
	{
		/* rounding carried into a new bit */
		mantissa >>= 1;
		exponent++;
		if(exponent >= TOML_EXP_LIMIT)
			return toml_infinity();
	}
	return toml_scale(mantissa, exponent - TOML_MANT_BITS);
}

/* Splits a finite x > 0 into the mantissa and exponent described above. */
static void toml_decompose(double x, toml_uint64 *mantissa, int *exponent)
{
	int e;

	e = 0;
	while(x >= 4294967296.0)
	{
		x *= 1.0 / 4294967296.0;
		e += 32;
	}
	while(x < 1.0 / 4294967296.0)
	{
		x *= 4294967296.0;
		e -= 32;
	}
	while(x >= 1.0)
	{
		x *= 0.5;
		e++;
	}
	while(x < 0.5)
	{
		x *= 2.0;
		e--;
	}
	/* x is in [0.5, 1) and has DBL_MANT_DIG bits */
	*mantissa = (toml_uint64)(x * toml_scale(1, DBL_MANT_DIG));
	*exponent = e - 1;
	if(*exponent < TOML_EXP_MIN)
	{
		*mantissa >>= TOML_EXP_MIN - *exponent;
		*exponent = TOML_EXP_MIN;
	}
}

/* Rounds d, the exact value of mantissa * 2^(exponent - TOML_MANT_BITS), to
 * the fewest digits that still read back as the same double. */
static void toml_decimal_round_shortest(TomlDecimal *d, toml_uint64 mantissa, int exponent)
{
	TomlDecimal upper, lower;
	toml_uint64 mantissa_low;
	int exponent_low, inclusive, upper_delta, ok_down, ok_up;
	int ui, mi, li, l, m, u;

	if(mantissa == 0)
	{
		d->nd = 0;
		return;
	}
	/* Already shortest if 10^(dp - nd) > 2^(exponent - mantbits); log2(10) > 3.32 */
	if(exponent > TOML_EXP_MIN && 332L * (d->dp - d->nd) >= 100L * (exponent - TOML_MANT_BITS))
		return;
	/* upper bound: halfway to the next double up */
	toml_decimal_assign(&upper, mantissa * 2 + 1);
	toml_decimal_shift(&upper, exponent - TOML_MANT_BITS - 1);
	/* lower bound: halfway to the next double down, which has a smaller
	 * exponent when mantissa is a power of two (and not subnormal) */
	if(mantissa > (toml_uint64)1 << TOML_MANT_BITS || exponent == TOML_EXP_MIN)
	{
		mantissa_low = mantissa - 1;
		exponent_low = exponent;
	}
	else
	{
		mantissa_low = mantissa * 2 - 1;
		exponent_low = exponent - 1;
	}
	toml_decimal_assign(&lower, mantissa_low * 2 + 1);
	toml_decimal_shift(&lower, exponent_low - TOML_MANT_BITS - 1);
	/* the bounds themselves round to the original only if its mantissa is
	 * even (round half to even) */
	inclusive = (mantissa % 2) == 0;
	/* upper_delta: 0 = d and upper agree so far; 1 = they differ by one in
	 * an earlier digit, followed by 9s in d and 0s in upper; 2 = rounding d
	 * up certainly stays below upper */
	upper_delta = 0;
	for(ui = 0; ; ui++)
	{
		mi = ui - (int)upper.dp + (int)d->dp;
		if(mi >= d->nd)
			break;
		li = ui - (int)upper.dp + (int)lower.dp;
		l = (li >= 0 && li < lower.nd) ? lower.d[li] : 0;
		m = mi >= 0 ? d->d[mi] : 0;
		u = ui < upper.nd ? upper.d[ui] : 0;
		ok_down = l != m || (inclusive && li + 1 == lower.nd);
		if(upper_delta == 0 && m + 1 < u)
			upper_delta = 2;
		else if(upper_delta == 0 && m != u)
			upper_delta = 1;
		else if(upper_delta == 1 && (m != 9 || u != 0))
			upper_delta = 2;
		ok_up = upper_delta > 0 && (inclusive || upper_delta > 1 || ui + 1 < upper.nd);
		if(ok_down && ok_up)
		{
			toml_decimal_round(d, mi + 1);
			return;
		}
		if(ok_down)
		{
			toml_decimal_round_down(d, mi + 1);
			return;
		}
		if(ok_up)
		{
			toml_decimal_round_up(d, mi + 1);
			return;
		}
	}
}

/* x < 0, including -0.0 on systems that have it. */
static int toml_is_negative(double x)
{
	double zero, minus_zero;

	if(x < 0.0)
		return TOML_TRUE;
	if(x != 0.0)
		return TOML_FALSE;
	zero = 0.0;
	minus_zero = -zero;
	if(memcmp(&zero, &minus_zero, sizeof(double)) == 0)
		return TOML_FALSE;
	return memcmp(&x, &minus_zero, sizeof(double)) == 0;
}

/* ======================================================================== */
/* parser state and errors                                                  */
/* ======================================================================== */

typedef struct{
	const unsigned char *text;
	size_t length;
	size_t pos;
	size_t start;            /* 3 if the document starts with a BOM */
	TomlValue *root;
	TomlValue *table;        /* where key/value pairs currently go */
	char *buffer;            /* scratch space for keys and strings */
	size_t buffer_length;
	size_t buffer_capacity;
	TomlError *error;
	int failed;
	TomlDecimal decimal;
}TomlParser;

static void toml_error_set(TomlError *error, TomlStatus status, unsigned long line, unsigned long column, const char *message)
{
	size_t length;

	if(error == NULL)
		return;
	error->status = status;
	error->line = line;
	error->column = column;
	length = strlen(message);
	if(length >= TOML_ERROR_MESSAGE_SIZE)
		length = TOML_ERROR_MESSAGE_SIZE - 1;
	memcpy(error->message, message, length);
	error->message[length] = '\0';
}

/* Records the first error, at byte offset pos; returns TOML_FALSE so that
 * callers can write `return toml_fail(...)`. Line and column are worked out
 * here, so the parser does not track them on the fast path. */
static int toml_fail(TomlParser *p, size_t pos, TomlStatus status, const char *message)
{
	unsigned long line, column;
	size_t i, line_start;

	if(p->failed)
		return TOML_FALSE;
	p->failed = TOML_TRUE;
	if(pos > p->length)
		pos = p->length;
	line = 1;
	line_start = p->start;
	for(i = p->start; i < pos; i++)
	{
		if(p->text[i] == '\n')
		{
			line++;
			line_start = i + 1;
		}
	}
	/* column in characters: count bytes that do not continue a UTF-8 sequence */
	column = 1;
	for(i = line_start; i < pos; i++)
		if((p->text[i] & 0xC0) != 0x80)
			column++;
	toml_error_set(p->error, status, line, column, message);
	return TOML_FALSE;
}

/* toml_fail() with a message of the form: before "name" after. The name is
 * shortened if needed, and bytes that are not printable ASCII show as '?'. */
static int toml_fail_name(TomlParser *p, size_t pos, TomlStatus status, const char *before, const char *name, size_t length, const char *after)
{
	char message[TOML_ERROR_MESSAGE_SIZE];
	size_t used, room, i, after_length;
	unsigned char c;
	int shortened;

	/* `before` and `after` are short literals, so `room` cannot underflow */
	after_length = strlen(after);
	used = strlen(before);
	memcpy(message, before, used);
	message[used++] = '"';
	/* what is left after the quotes, `after` and the '\0' */
	room = TOML_ERROR_MESSAGE_SIZE - used - after_length - 2;
	shortened = length > room;
	if(shortened)
		length = room - 3;
	for(i = 0; i < length; i++)
	{
		c = (unsigned char)name[i];
		message[used++] = (c >= 0x20 && c < 0x7F) ? (char)c : '?';
	}
	if(shortened)
	{
		message[used++] = '.';
		message[used++] = '.';
		message[used++] = '.';
	}
	message[used++] = '"';
	memcpy(message + used, after, after_length);
	message[used + after_length] = '\0';
	return toml_fail(p, pos, status, message);
}

static int toml_nomem(TomlParser *p)
{
	return toml_fail(p, p->pos, TOML_ERROR_NOMEM, "out of memory");
}

/* ---- scratch buffer ---------------------------------------------------- */

static int toml_buffer_reserve(TomlParser *p, size_t extra)
{
	size_t capacity;
	char *grown;

	if(p->buffer_capacity - p->buffer_length > extra)
		return TOML_TRUE;
	if(extra > ((size_t)-1) / 4 - p->buffer_length)
		return toml_nomem(p);
	capacity = p->buffer_capacity == 0 ? 64 : p->buffer_capacity;
	while(capacity - p->buffer_length <= extra)
		capacity *= 2;
	grown = (char *)realloc(p->buffer, capacity);
	if(grown == NULL)
		return toml_nomem(p);
	p->buffer = grown;
	p->buffer_capacity = capacity;
	return TOML_TRUE;
}

static int toml_buffer_append(TomlParser *p, const unsigned char *data, size_t length)
{
	if(!toml_buffer_reserve(p, length))
		return TOML_FALSE;
	memcpy(p->buffer + p->buffer_length, data, length);
	p->buffer_length += length;
	return TOML_TRUE;
}

static int toml_buffer_byte(TomlParser *p, unsigned int c)
{
	if(!toml_buffer_reserve(p, 1))
		return TOML_FALSE;
	p->buffer[p->buffer_length++] = (char)(unsigned char)c;
	return TOML_TRUE;
}

/* Appends code point cp (already checked to be a Unicode scalar value). */
static int toml_buffer_utf8(TomlParser *p, unsigned long cp)
{
	if(!toml_buffer_reserve(p, 4))
		return TOML_FALSE;
	if(cp < 0x80)
		p->buffer[p->buffer_length++] = (char)cp;
	else if(cp < 0x800)
	{
		p->buffer[p->buffer_length++] = (char)(unsigned char)(0xC0 | (cp >> 6));
		p->buffer[p->buffer_length++] = (char)(unsigned char)(0x80 | (cp & 0x3F));
	}
	else if(cp < 0x10000)
	{
		p->buffer[p->buffer_length++] = (char)(unsigned char)(0xE0 | (cp >> 12));
		p->buffer[p->buffer_length++] = (char)(unsigned char)(0x80 | ((cp >> 6) & 0x3F));
		p->buffer[p->buffer_length++] = (char)(unsigned char)(0x80 | (cp & 0x3F));
	}
	else
	{
		p->buffer[p->buffer_length++] = (char)(unsigned char)(0xF0 | (cp >> 18));
		p->buffer[p->buffer_length++] = (char)(unsigned char)(0x80 | ((cp >> 12) & 0x3F));
		p->buffer[p->buffer_length++] = (char)(unsigned char)(0x80 | ((cp >> 6) & 0x3F));
		p->buffer[p->buffer_length++] = (char)(unsigned char)(0x80 | (cp & 0x3F));
	}
	return TOML_TRUE;
}

/* ---- adding values to the tree ----------------------------------------- */

/* Adds a key (the scratch buffer) to table with an empty value, which the
 * caller fills in. The key must not already exist. */
static TomlValue *toml_table_add(TomlParser *p, TomlValue *table, size_t key_pos)
{
	TomlValue *value;
	char *key;

	if(table->depth >= TOML_MAX_DEPTH)
	{
		toml_fail(p, key_pos, TOML_ERROR_DEPTH, "tables and arrays are nested too deeply");
		return NULL;
	}
	if(!toml_reserve(table))
	{
		toml_nomem(p);
		return NULL;
	}
	key = (char *)malloc(p->buffer_length + 1);
	if(key == NULL)
	{
		toml_nomem(p);
		return NULL;
	}
	value = toml_value_new(TOML_TYPE_NONE, table->depth + 1);
	if(value == NULL)
	{
		free(key);
		toml_nomem(p);
		return NULL;
	}
	memcpy(key, p->buffer, p->buffer_length);
	key[p->buffer_length] = '\0';
	table->keys[table->count] = key;
	table->key_lengths[table->count] = p->buffer_length;
	table->children[table->count] = value;
	table->count++;
	if(table->count >= TOML_HASH_MIN && table->count * 2 > table->slot_count)
	{
		if(!toml_table_rehash(table, table->slot_count == 0 ? TOML_HASH_FIRST_SIZE : table->slot_count * 2))
		{
			toml_nomem(p);
			return NULL;
		}
	}
	else if(table->slot_count != 0)
		toml_slot_insert(table->slots, table->slot_count, key, p->buffer_length, table->count - 1);
	return value;
}

static TomlValue *toml_array_add(TomlParser *p, TomlValue *array, size_t pos)
{
	TomlValue *value;

	if(array->depth >= TOML_MAX_DEPTH)
	{
		toml_fail(p, pos, TOML_ERROR_DEPTH, "tables and arrays are nested too deeply");
		return NULL;
	}
	if(!toml_reserve(array))
	{
		toml_nomem(p);
		return NULL;
	}
	value = toml_value_new(TOML_TYPE_NONE, array->depth + 1);
	if(value == NULL)
	{
		toml_nomem(p);
		return NULL;
	}
	array->children[array->count++] = value;
	return value;
}

/* ======================================================================== */
/* lexing                                                                   */
/* ======================================================================== */

/* The byte at pos + offset, or -1 past the end. */
static int toml_peek(const TomlParser *p, size_t offset)
{
	if(p->pos + offset >= p->length || p->pos + offset < p->pos)
		return -1;
	return p->text[p->pos + offset];
}

static int toml_is_digit(int c)
{
	return c >= '0' && c <= '9';
}

static int toml_is_bare(int c)
{
	return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
}

/* Control characters, which TOML allows nowhere except TAB (and newlines in
 * multi-line strings). */
static int toml_is_control(int c)
{
	return (c < 0x20 && c != '\t') || c == 0x7F;
}

/* The whole document must be well-formed UTF-8: no overlong forms, no
 * surrogates, nothing above U+10FFFF. Checking it once up front means the
 * rest of the parser can treat every byte >= 0x80 as part of a valid
 * character. */
static int toml_check_utf8(TomlParser *p)
{
	const unsigned char *s;
	unsigned long cp, min;
	size_t i, need, k;
	unsigned int c;

	s = p->text;
	i = 0;
	while(i < p->length)
	{
		c = s[i];
		if(c < 0x80)
		{
			i++;
			continue;
		}
		if(c >= 0xC2 && c <= 0xDF)
		{
			need = 1;
			cp = c & 0x1F;
			min = 0x80;
		}
		else if(c >= 0xE0 && c <= 0xEF)
		{
			need = 2;
			cp = c & 0x0F;
			min = 0x800;
		}
		else if(c >= 0xF0 && c <= 0xF4)
		{
			need = 3;
			cp = c & 0x07;
			min = 0x10000;
		}
		else
			return toml_fail(p, i, TOML_ERROR_ENCODING, "invalid UTF-8");
		if(p->length - i <= need)
			return toml_fail(p, i, TOML_ERROR_ENCODING, "invalid UTF-8: truncated character");
		for(k = 1; k <= need; k++)
		{
			if((s[i + k] & 0xC0) != 0x80)
				return toml_fail(p, i, TOML_ERROR_ENCODING, "invalid UTF-8");
			cp = (cp << 6) | (s[i + k] & 0x3F);
		}
		if(cp < min)
			return toml_fail(p, i, TOML_ERROR_ENCODING, "invalid UTF-8: overlong encoding");
		if(cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
			return toml_fail(p, i, TOML_ERROR_ENCODING, "invalid UTF-8: not a Unicode scalar value");
		i += need + 1;
	}
	return TOML_TRUE;
}

static void toml_skip_ws(TomlParser *p)
{
	while(p->pos < p->length && (p->text[p->pos] == ' ' || p->text[p->pos] == '\t'))
		p->pos++;
}

/* At '#': skips the comment, stopping at the newline. */
static int toml_skip_comment(TomlParser *p)
{
	unsigned int c;

	p->pos++;
	while(p->pos < p->length)
	{
		c = p->text[p->pos];
		if(c == '\n' || (c == '\r' && toml_peek(p, 1) == '\n'))
			return TOML_TRUE;
		if(toml_is_control((int)c))
			return toml_fail(p, p->pos, TOML_ERROR_SYNTAX, c == '\r' ? "carriage return without a line feed" : "control character in a comment");
		p->pos++;
	}
	return TOML_TRUE;
}

/* Skips whitespace, comments and newlines (inside arrays and inline tables). */
static int toml_skip_space(TomlParser *p)
{
	int c;

	for(;;)
	{
		toml_skip_ws(p);
		c = toml_peek(p, 0);
		if(c == '#')
		{
			if(!toml_skip_comment(p))
				return TOML_FALSE;
		}
		else if(c == '\n')
			p->pos++;
		else if(c == '\r' && toml_peek(p, 1) == '\n')
			p->pos += 2;
		else
			return TOML_TRUE;
	}
}

/* After a key/value pair or a header: optional whitespace and comment, then
 * a newline or the end of the document. */
static int toml_expect_line_end(TomlParser *p, const char *message)
{
	int c;

	toml_skip_ws(p);
	if(toml_peek(p, 0) == '#' && !toml_skip_comment(p))
		return TOML_FALSE;
	c = toml_peek(p, 0);
	if(c == -1)
		return TOML_TRUE;
	if(c == '\n')
	{
		p->pos++;
		return TOML_TRUE;
	}
	if(c == '\r' && toml_peek(p, 1) == '\n')
	{
		p->pos += 2;
		return TOML_TRUE;
	}
	return toml_fail(p, p->pos, TOML_ERROR_SYNTAX, c == '\r' ? "carriage return without a line feed" : message);
}

/* ---- strings ----------------------------------------------------------- */

static int toml_hex_value(int c)
{
	if(c >= '0' && c <= '9')
		return c - '0';
	if(c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if(c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

/* At '\\' in a basic string: appends the escaped character. */
static int toml_parse_escape(TomlParser *p)
{
	unsigned long cp;
	size_t start;
	int c, digits, i, v;

	start = p->pos;
	p->pos++;
	c = toml_peek(p, 0);
	digits = 0;
	cp = 0;
	switch(c)
	{
		case 'b' :
			cp = 0x08;
			break;
		case 't' :
			cp = 0x09;
			break;
		case 'n' :
			cp = 0x0A;
			break;
		case 'f' :
			cp = 0x0C;
			break;
		case 'r' :
			cp = 0x0D;
			break;
		case 'e' :
			cp = 0x1B;
			break;
		case '"' :
			cp = 0x22;
			break;
		case '\\' :
			cp = 0x5C;
			break;
		case 'x' :
			digits = 2;
			break;
		case 'u' :
			digits = 4;
			break;
		case 'U' :
			digits = 8;
			break;
		default :
			return toml_fail(p, start, TOML_ERROR_SYNTAX, "invalid escape sequence");
	}
	p->pos++;
	for(i = 0; i < digits; i++)
	{
		v = toml_hex_value(toml_peek(p, 0));
		if(v < 0)
			return toml_fail(p, start, TOML_ERROR_SYNTAX, digits == 2 ? "\\x needs 2 hex digits" :
				digits == 4 ? "\\u needs 4 hex digits" : "\\U needs 8 hex digits");
		cp = cp * 16 + (unsigned long)v;
		p->pos++;
	}
	if(cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
		return toml_fail(p, start, TOML_ERROR_SYNTAX, "escape is not a Unicode scalar value");
	return toml_buffer_utf8(p, cp);
}

/* Appends the run of ordinary characters at pos: everything except the
 * quote, the backslash (if `escapes`), newlines and control characters. */
static int toml_string_run(TomlParser *p, int quote, int escapes)
{
	size_t start;
	unsigned int c;

	start = p->pos;
	while(p->pos < p->length)
	{
		c = p->text[p->pos];
		if((int)c == quote || (escapes && c == '\\') || toml_is_control((int)c))
			break;
		p->pos++;
	}
	return toml_buffer_append(p, p->text + start, p->pos - start);
}

/* "basic" or 'literal' string on one line, appended to the buffer. */
static int toml_parse_string(TomlParser *p, int quote)
{
	size_t start;
	int c;

	start = p->pos;
	p->pos++;
	for(;;)
	{
		if(!toml_string_run(p, quote, quote == '"'))
			return TOML_FALSE;
		c = toml_peek(p, 0);
		if(c == quote)
		{
			p->pos++;
			return TOML_TRUE;
		}
		if(c == '\\')
		{
			if(!toml_parse_escape(p))
				return TOML_FALSE;
		}
		else if(c == -1 || c == '\n' || c == '\r')
			return toml_fail(p, start, TOML_ERROR_SYNTAX, "unterminated string");
		else
			return toml_fail(p, p->pos, TOML_ERROR_SYNTAX, "control character in a string");
	}
}

/* """multi-line basic""" or '''multi-line literal''' string. */
static int toml_parse_multiline_string(TomlParser *p, int quote)
{
	size_t start, n, look;
	int c;

	start = p->pos;
	p->pos += 3;
	/* a newline straight after the opening delimiter is trimmed */
	if(toml_peek(p, 0) == '\n')
		p->pos++;
	else if(toml_peek(p, 0) == '\r' && toml_peek(p, 1) == '\n')
		p->pos += 2;
	for(;;)
	{
		if(!toml_string_run(p, quote, quote == '"'))
			return TOML_FALSE;
		c = toml_peek(p, 0);
		if(c == quote)
		{
			/* one or two quotes are content; three end the string, and up to
			 * two more before them are content too */
			n = 0;
			while(toml_peek(p, n) == quote)
				n++;
			if(n < 3)
			{
				if(!toml_buffer_append(p, p->text + p->pos, n))
					return TOML_FALSE;
				p->pos += n;
				continue;
			}
			if(n > 5)
				return toml_fail(p, p->pos, TOML_ERROR_SYNTAX, "too many quotes at the end of a multi-line string");
			if(!toml_buffer_append(p, p->text + p->pos, n - 3))
				return TOML_FALSE;
			p->pos += n;
			return TOML_TRUE;
		}
		if(c == '\\')
		{
			/* line-ending backslash: drop it and all whitespace and newlines
			 * that follow */
			look = p->pos + 1;
			while(look < p->length && (p->text[look] == ' ' || p->text[look] == '\t'))
				look++;
			if(look < p->length && (p->text[look] == '\n' ||
				(p->text[look] == '\r' && look + 1 < p->length && p->text[look + 1] == '\n')))
			{
				p->pos = look;
				for(;;)
				{
					c = toml_peek(p, 0);
					if(c == ' ' || c == '\t' || c == '\n')
						p->pos++;
					else if(c == '\r' && toml_peek(p, 1) == '\n')
						p->pos += 2;
					else
						break;
				}
			}
			else if(!toml_parse_escape(p))
				return TOML_FALSE;
		}
		else if(c == '\n')
		{
			if(!toml_buffer_byte(p, '\n'))
				return TOML_FALSE;
			p->pos++;
		}
		else if(c == '\r' && toml_peek(p, 1) == '\n')
		{
			if(!toml_buffer_append(p, p->text + p->pos, 2))
				return TOML_FALSE;
			p->pos += 2;
		}
		else if(c == -1)
			return toml_fail(p, start, TOML_ERROR_SYNTAX, "unterminated multi-line string");
		else
			return toml_fail(p, p->pos, TOML_ERROR_SYNTAX, c == '\r' ?
				"carriage return without a line feed" : "control character in a string");
	}
}

/* ---- keys -------------------------------------------------------------- */

/* One part of a key (bare, "basic" or 'literal'), left in the buffer. */
static int toml_parse_simple_key(TomlParser *p)
{
	size_t start;
	int c;

	p->buffer_length = 0;
	c = toml_peek(p, 0);
	if(c == '"' || c == '\'')
	{
		if(toml_peek(p, 1) == c && toml_peek(p, 2) == c)
			return toml_fail(p, p->pos, TOML_ERROR_SYNTAX, "a key cannot be a multi-line string");
		return toml_parse_string(p, c);
	}
	start = p->pos;
	while(p->pos < p->length && toml_is_bare(p->text[p->pos]))
		p->pos++;
	if(p->pos == start)
		return toml_fail(p, start, TOML_ERROR_SYNTAX, c == -1 ? "expected a key, found the end of the document" :
			c == '=' ? "a key is missing before '='" : "expected a key");
	return toml_buffer_append(p, p->text + start, p->pos - start);
}

/* ---- numbers ----------------------------------------------------------- */

static int toml_digit_value(int c, int base)
{
	int v;

	v = toml_hex_value(c);
	return v < base ? v : -1;
}

/* DIGIT *( DIGIT / "_" DIGIT ) in the given base, from *i. */
static int toml_scan_digits(const unsigned char *s, size_t *i, size_t end, int base)
{
	size_t j;

	j = *i;
	if(j >= end || toml_digit_value(s[j], base) < 0)
		return TOML_FALSE;
	j++;
	while(j < end)
	{
		if(toml_digit_value(s[j], base) >= 0)
			j++;
		else if(s[j] == '_' && j + 1 < end && toml_digit_value(s[j + 1], base) >= 0)
			j += 2;
		else
			break;
	}
	*i = j;
	return TOML_TRUE;
}

static int toml_set_integer(TomlParser *p, TomlValue *value, size_t at, int negative, size_t from, size_t to, int base)
{
	toml_uint64 magnitude, limit;
	size_t i;
	int digit;

	limit = (toml_uint64)TOML_INT64_MAX + (negative ? 1 : 0);
	magnitude = 0;
	for(i = from; i < to; i++)
	{
		if(p->text[i] == '_')
			continue;
		digit = toml_digit_value(p->text[i], base);
		if(magnitude > (limit - (toml_uint64)digit) / (toml_uint64)base)
			return toml_fail(p, at, TOML_ERROR_RANGE, "integer does not fit in 64 bits");
		magnitude = magnitude * (toml_uint64)base + (toml_uint64)digit;
	}
	value->type = TOML_TYPE_INTEGER;
	if(negative && magnitude != 0)
		value->integer = -(toml_int64)(magnitude - 1) - 1;
	else
		value->integer = (toml_int64)magnitude;
	return TOML_TRUE;
}

/* Appends the digits in s[from..to) (skipping '_') to a. Integer digits
 * move the decimal point right; leading zeros of a fraction move it left. */
static void toml_decimal_add_digits(TomlDecimal *a, const unsigned char *s, size_t from, size_t to, int fraction)
{
	size_t i;
	int digit;

	for(i = from; i < to; i++)
	{
		if(s[i] == '_')
			continue;
		digit = s[i] - '0';
		if(digit == 0 && a->nd == 0)
		{
			if(fraction && a->dp > -TOML_DECIMAL_LIMIT)
				a->dp--;
			continue;
		}
		if(!fraction && a->dp < TOML_DECIMAL_LIMIT)
			a->dp++;
		if(a->nd < TOML_DECIMAL_DIGITS)
			a->d[a->nd++] = (unsigned char)digit;
		else if(digit != 0)
			a->trunc = TOML_TRUE;
	}
}

/* Builds the decimal from the digit ranges of a float and converts it.
 * Floats too large for a double become +/-inf, as in Python. */
static void toml_set_float(TomlParser *p, TomlValue *value, int negative,
	size_t int_from, size_t int_to, size_t frac_from, size_t frac_to, int exp_negative, size_t exp_from, size_t exp_to)
{
	TomlDecimal *a;
	double number;
	long exponent;
	size_t i;

	a = &p->decimal;
	a->nd = 0;
	a->dp = 0;
	a->trunc = TOML_FALSE;
	toml_decimal_add_digits(a, p->text, int_from, int_to, TOML_FALSE);
	toml_decimal_add_digits(a, p->text, frac_from, frac_to, TOML_TRUE);
	exponent = 0;
	for(i = exp_from; i < exp_to; i++)
		if(p->text[i] != '_' && exponent < TOML_DECIMAL_LIMIT)
			exponent = exponent * 10 + (p->text[i] - '0');
	a->dp += exp_negative ? -exponent : exponent;
	toml_decimal_trim(a);
	number = toml_decimal_to_double(a);
	value->type = TOML_TYPE_FLOAT;
	value->number = negative ? -number : number;
}

/* A number token is the run of characters that can appear in one; the token
 * is then checked against the grammar as a whole. */
static int toml_is_number_char(int c)
{
	return toml_is_bare(c) || c == '+' || c == '.';
}

static int toml_parse_number(TomlParser *p, TomlValue *value)
{
	size_t start, end, i, int_from, int_to, frac_from, frac_to, exp_from, exp_to;
	const unsigned char *s;
	int negative, exp_negative, base;

	s = p->text;
	start = p->pos;
	end = start;
	while(end < p->length && toml_is_number_char(s[end]))
		end++;
	p->pos = end;
	i = start;
	negative = TOML_FALSE;
	if(s[i] == '+' || s[i] == '-')
	{
		negative = s[i] == '-';
		i++;
	}
	if(end - i == 3 && (memcmp(s + i, "inf", 3) == 0 || memcmp(s + i, "nan", 3) == 0))
	{
		value->type = TOML_TYPE_FLOAT;
		value->number = s[i] == 'i' ? toml_infinity() : toml_nan();
		if(negative)
			value->number = -value->number;
		return TOML_TRUE;
	}
	/* 0x 0o 0b: no sign, lower case prefix, leading zeros allowed */
	if(i == start && end - i > 2 && s[i] == '0' && (s[i + 1] == 'x' || s[i + 1] == 'o' || s[i + 1] == 'b'))
	{
		base = s[i + 1] == 'x' ? 16 : s[i + 1] == 'o' ? 8 : 2;
		i += 2;
		int_from = i;
		if(!toml_scan_digits(s, &i, end, base) || i != end)
			return toml_fail(p, start, TOML_ERROR_SYNTAX, "invalid number");
		return toml_set_integer(p, value, start, TOML_FALSE, int_from, end, base);
	}
	int_from = i;
	if(!toml_scan_digits(s, &i, end, 10))
		return toml_fail(p, start, TOML_ERROR_SYNTAX, "invalid number");
	int_to = i;
	if(s[int_from] == '0' && int_to - int_from > 1)
		return toml_fail(p, start, TOML_ERROR_SYNTAX, "leading zeros are not allowed");
	frac_from = frac_to = int_to;
	exp_from = exp_to = int_to;
	exp_negative = TOML_FALSE;
	if(i < end && s[i] == '.')
	{
		i++;
		frac_from = i;
		if(!toml_scan_digits(s, &i, end, 10))
			return toml_fail(p, start, TOML_ERROR_SYNTAX, "a decimal point must have digits on both sides");
		frac_to = i;
	}
	if(i < end && (s[i] == 'e' || s[i] == 'E'))
	{
		i++;
		if(i < end && (s[i] == '+' || s[i] == '-'))
		{
			exp_negative = s[i] == '-';
			i++;
		}
		exp_from = i;
		if(!toml_scan_digits(s, &i, end, 10))
			return toml_fail(p, start, TOML_ERROR_SYNTAX, "invalid exponent");
		exp_to = i;
	}
	if(i != end)
		return toml_fail(p, start, TOML_ERROR_SYNTAX, "invalid number");
	/* neither a fraction nor an exponent: an integer */
	if(frac_from == int_to && exp_from == int_to)
		return toml_set_integer(p, value, start, negative, int_from, int_to, 10);
	toml_set_float(p, value, negative, int_from, int_to, frac_from, frac_to, exp_negative, exp_from, exp_to);
	return TOML_TRUE;
}

/* ---- dates and times --------------------------------------------------- */

/* Exactly `count` digits. */
static int toml_fixed_digits(TomlParser *p, int count, int *out)
{
	int i, c;

	*out = 0;
	for(i = 0; i < count; i++)
	{
		c = toml_peek(p, 0);
		if(!toml_is_digit(c))
			return TOML_FALSE;
		*out = *out * 10 + (c - '0');
		p->pos++;
	}
	return TOML_TRUE;
}

static int toml_expect_char(TomlParser *p, int c)
{
	if(toml_peek(p, 0) != c)
		return TOML_FALSE;
	p->pos++;
	return TOML_TRUE;
}

static int toml_days_in_month(int year, int month)
{
	static const int days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

	if(month == 2 && year % 4 == 0 && (year % 100 != 0 || year % 400 == 0))
		return 29;
	return days[month - 1];
}

/* RFC 3339 date-time or date (has_date), or time; seconds are optional
 * (TOML 1.1). */
static int toml_parse_datetime(TomlParser *p, TomlValue *value, int has_date)
{
	TomlDateTime *dt;
	int has_time, c, digit, digits, sign, hours, minutes;
	size_t start;

	dt = &value->datetime;
	start = p->pos;
	has_time = !has_date;
	if(has_date)
	{
		if(!toml_fixed_digits(p, 4, &dt->year) || !toml_expect_char(p, '-') || !toml_fixed_digits(p, 2, &dt->month) ||
			!toml_expect_char(p, '-') || !toml_fixed_digits(p, 2, &dt->day))
			return toml_fail(p, start, TOML_ERROR_SYNTAX, "invalid date (expected YYYY-MM-DD)");
		if(dt->month < 1 || dt->month > 12 || dt->day < 1 || dt->day > toml_days_in_month(dt->year, dt->month))
			return toml_fail(p, start, TOML_ERROR_RANGE, "no such date");
		c = toml_peek(p, 0);
		if(c == 'T' || c == 't' || (c == ' ' && toml_is_digit(toml_peek(p, 1)) && toml_is_digit(toml_peek(p, 2)) && toml_peek(p, 3) == ':'))
		{
			p->pos++;
			has_time = TOML_TRUE;
		}
	}
	if(has_time)
	{
		if(!toml_fixed_digits(p, 2, &dt->hour) || !toml_expect_char(p, ':') || !toml_fixed_digits(p, 2, &dt->minute))
			return toml_fail(p, start, TOML_ERROR_SYNTAX, "invalid time (expected HH:MM or HH:MM:SS)");
		if(toml_peek(p, 0) == ':')
		{
			p->pos++;
			if(!toml_fixed_digits(p, 2, &dt->second))
				return toml_fail(p, start, TOML_ERROR_SYNTAX, "invalid time (expected HH:MM:SS)");
			if(toml_peek(p, 0) == '.')
			{
				p->pos++;
				if(!toml_is_digit(toml_peek(p, 0)))
					return toml_fail(p, start, TOML_ERROR_SYNTAX, "a decimal point must be followed by digits");
				/* fractions are truncated to nanoseconds */
				digits = 0;
				while(toml_is_digit(c = toml_peek(p, 0)))
				{
					digit = c - '0';
					if(digits < 9)
						dt->nanosecond = dt->nanosecond * 10 + digit;
					digits++;
					p->pos++;
				}
				for(; digits < 9; digits++)
					dt->nanosecond *= 10;
			}
		}
		/* 60 allows for a leap second */
		if(dt->hour > 23 || dt->minute > 59 || dt->second > 60)
			return toml_fail(p, start, TOML_ERROR_RANGE, "no such time");
	}
	if(has_date && has_time)
	{
		c = toml_peek(p, 0);
		if(c == 'Z' || c == 'z')
		{
			p->pos++;
			value->type = TOML_TYPE_OFFSET_DATETIME;
		}
		else if(c == '+' || c == '-')
		{
			sign = c == '-' ? -1 : 1;
			p->pos++;
			if(!toml_fixed_digits(p, 2, &hours) || !toml_expect_char(p, ':') || !toml_fixed_digits(p, 2, &minutes))
				return toml_fail(p, start, TOML_ERROR_SYNTAX, "invalid time zone offset (expected +HH:MM)");
			if(hours > 23 || minutes > 59)
				return toml_fail(p, start, TOML_ERROR_RANGE, "no such time zone offset");
			dt->offset_minutes = sign * (hours * 60 + minutes);
			value->type = TOML_TYPE_OFFSET_DATETIME;
		}
		else
			value->type = TOML_TYPE_LOCAL_DATETIME;
	}
	else if(has_date)
		value->type = TOML_TYPE_LOCAL_DATE;
	else
		value->type = TOML_TYPE_LOCAL_TIME;
	return TOML_TRUE;
}

/* ======================================================================== */
/* structure                                                                */
/* ======================================================================== */

static int toml_parse_value(TomlParser *p, TomlValue *value);
static int toml_parse_keyval(TomlParser *p, TomlValue *table);

static int toml_take_string(TomlParser *p, TomlValue *value)
{
	value->string = (char *)malloc(p->buffer_length + 1);
	if(value->string == NULL)
		return toml_nomem(p);
	memcpy(value->string, p->buffer, p->buffer_length);
	value->string[p->buffer_length] = '\0';
	value->string_length = p->buffer_length;
	value->type = TOML_TYPE_STRING;
	return TOML_TRUE;
}

static int toml_parse_array(TomlParser *p, TomlValue *array)
{
	TomlValue *item;
	size_t start;
	int c;

	start = p->pos;
	array->type = TOML_TYPE_ARRAY;
	array->flags = TOML_FLAG_INLINE;
	p->pos++;
	for(;;)
	{
		if(!toml_skip_space(p))
			return TOML_FALSE;
		c = toml_peek(p, 0);
		if(c == ']')
		{
			p->pos++;
			return TOML_TRUE;
		}
		if(c == -1)
			return toml_fail(p, start, TOML_ERROR_SYNTAX, "unterminated array");
		item = toml_array_add(p, array, p->pos);
		if(item == NULL || !toml_parse_value(p, item) || !toml_skip_space(p))
			return TOML_FALSE;
		c = toml_peek(p, 0);
		if(c == ',')
			p->pos++;
		else if(c == ']')
		{
			p->pos++;
			return TOML_TRUE;
		}
		else if(c == -1)
			return toml_fail(p, start, TOML_ERROR_SYNTAX, "unterminated array");
		else
			return toml_fail(p, p->pos, TOML_ERROR_SYNTAX, "expected ',' or ']' after an array element");
	}
}

/* TOML 1.1: may span lines, may contain comments, may end with a comma. */
static int toml_parse_inline_table(TomlParser *p, TomlValue *table)
{
	size_t start;
	int c;

	start = p->pos;
	table->type = TOML_TYPE_TABLE;
	table->flags = TOML_FLAG_INLINE;
	p->pos++;
	for(;;)
	{
		if(!toml_skip_space(p))
			return TOML_FALSE;
		c = toml_peek(p, 0);
		if(c == '}')
		{
			p->pos++;
			return TOML_TRUE;
		}
		if(c == -1)
			return toml_fail(p, start, TOML_ERROR_SYNTAX, "unterminated inline table");
		if(!toml_parse_keyval(p, table) || !toml_skip_space(p))
			return TOML_FALSE;
		c = toml_peek(p, 0);
		if(c == ',')
			p->pos++;
		else if(c == '}')
		{
			p->pos++;
			return TOML_TRUE;
		}
		else if(c == -1)
			return toml_fail(p, start, TOML_ERROR_SYNTAX, "unterminated inline table");
		else
			return toml_fail(p, p->pos, TOML_ERROR_SYNTAX, "expected ',' or '}' after a key/value pair");
	}
}

/* Recursion through arrays and inline tables is bounded by TOML_MAX_DEPTH:
 * every element is created one level deeper than its container. */
static int toml_parse_value(TomlParser *p, TomlValue *value)
{
	size_t n;
	int c;

	c = toml_peek(p, 0);
	if(c == '"' || c == '\'')
	{
		p->buffer_length = 0;
		if(toml_peek(p, 1) == c && toml_peek(p, 2) == c)
		{
			if(!toml_parse_multiline_string(p, c))
				return TOML_FALSE;
		}
		else if(!toml_parse_string(p, c))
			return TOML_FALSE;
		return toml_take_string(p, value);
	}
	if(c == '[')
		return toml_parse_array(p, value);
	if(c == '{')
		return toml_parse_inline_table(p, value);
	if(c == 't' && p->length - p->pos >= 4 && memcmp(p->text + p->pos, "true", 4) == 0)
	{
		value->type = TOML_TYPE_BOOLEAN;
		value->boolean = 1;
		p->pos += 4;
		return TOML_TRUE;
	}
	if(c == 'f' && p->length - p->pos >= 5 && memcmp(p->text + p->pos, "false", 5) == 0)
	{
		value->type = TOML_TYPE_BOOLEAN;
		value->boolean = 0;
		p->pos += 5;
		return TOML_TRUE;
	}
	if(toml_is_digit(c))
	{
		/* 1979-05-27... and 07:32... are dates and times, not numbers */
		n = 0;
		while(toml_is_digit(toml_peek(p, n)))
			n++;
		if(n == 4 && toml_peek(p, 4) == '-')
			return toml_parse_datetime(p, value, TOML_TRUE);
		if(n == 2 && toml_peek(p, 2) == ':')
			return toml_parse_datetime(p, value, TOML_FALSE);
		return toml_parse_number(p, value);
	}
	if(c == '+' || c == '-' || c == 'i' || c == 'n')
		return toml_parse_number(p, value);
	if(c == -1 || c == '\n' || c == '\r' || c == '#')
		return toml_fail(p, p->pos, TOML_ERROR_SYNTAX, "a value is missing");
	return toml_fail(p, p->pos, TOML_ERROR_SYNTAX, "expected a value");
}

/* key = value, inserted into `table`. A dotted key creates or extends tables
 * on the way, which then count as defined by dotted keys. */
static int toml_parse_keyval(TomlParser *p, TomlValue *table)
{
	TomlValue *child;
	size_t key_pos, index;

	for(;;)
	{
		key_pos = p->pos;
		if(!toml_parse_simple_key(p))
			return TOML_FALSE;
		toml_skip_ws(p);
		if(toml_peek(p, 0) != '.')
			break;
		p->pos++;
		toml_skip_ws(p);
		index = toml_table_find(table, p->buffer, p->buffer_length);
		if(index == TOML_NOT_FOUND)
		{
			child = toml_table_add(p, table, key_pos);
			if(child == NULL)
				return TOML_FALSE;
			child->type = TOML_TYPE_TABLE;
			child->flags = TOML_FLAG_DOTTED;
		}
		else
		{
			child = table->children[index];
			if(child->type != TOML_TYPE_TABLE)
				return toml_fail_name(p, key_pos, TOML_ERROR_DUPLICATE, "key ", p->buffer, p->buffer_length, " already has a value that is not a table");
			if((child->flags & TOML_FLAG_INLINE) != 0)
				return toml_fail_name(p, key_pos, TOML_ERROR_DUPLICATE, "cannot add keys to inline table ", p->buffer, p->buffer_length, "");
			if((child->flags & TOML_FLAG_DEFINED) != 0)
				return toml_fail_name(p, key_pos, TOML_ERROR_DUPLICATE, "table ", p->buffer, p->buffer_length, " has a [header]; cannot add to it with dotted keys");
			/* an implicitly created table now counts as defined by dotted keys */
			child->flags = TOML_FLAG_DOTTED;
		}
		table = child;
	}
	if(toml_table_find(table, p->buffer, p->buffer_length) != TOML_NOT_FOUND)
		return toml_fail_name(p, key_pos, TOML_ERROR_DUPLICATE, "key ", p->buffer, p->buffer_length, " is defined more than once");
	if(toml_peek(p, 0) != '=')
		return toml_fail(p, p->pos, TOML_ERROR_SYNTAX, "expected '=' after a key");
	p->pos++;
	toml_skip_ws(p);
	child = toml_table_add(p, table, key_pos);
	if(child == NULL)
		return TOML_FALSE;
	return toml_parse_value(p, child);
}

/* [table] or [[array of tables]]; makes it the current table. */
static int toml_parse_header(TomlParser *p)
{
	TomlValue *table, *child;
	size_t start, key_pos, index;
	int is_array;

	start = p->pos;
	is_array = toml_peek(p, 1) == '[';
	p->pos += is_array ? 2 : 1;
	toml_skip_ws(p);
	table = p->root;
	for(;;)
	{
		key_pos = p->pos;
		if(!toml_parse_simple_key(p))
			return TOML_FALSE;
		toml_skip_ws(p);
		if(toml_peek(p, 0) != '.')
			break;
		p->pos++;
		toml_skip_ws(p);
		index = toml_table_find(table, p->buffer, p->buffer_length);
		if(index == TOML_NOT_FOUND)
		{
			child = toml_table_add(p, table, key_pos);
			if(child == NULL)
				return TOML_FALSE;
			child->type = TOML_TYPE_TABLE;
			child->flags = TOML_FLAG_IMPLICIT;
		}
		else
		{
			child = table->children[index];
			/* a parent that is an array of tables means its last element */
			if(child->type == TOML_TYPE_ARRAY && (child->flags & TOML_FLAG_TABLE_ARRAY) != 0)
				child = child->children[child->count - 1];
			else if(child->type != TOML_TYPE_TABLE)
				return toml_fail_name(p, key_pos, TOML_ERROR_DUPLICATE, "key ", p->buffer, p->buffer_length, " already has a value that is not a table");
			else if((child->flags & TOML_FLAG_INLINE) != 0)
				return toml_fail_name(p, key_pos, TOML_ERROR_DUPLICATE, "cannot add tables to inline table ", p->buffer, p->buffer_length, "");
		}
		table = child;
	}
	if(toml_peek(p, 0) != ']' || (is_array && toml_peek(p, 1) != ']'))
		return toml_fail(p, p->pos, TOML_ERROR_SYNTAX, is_array ? "expected ']]' to close the header" : "expected ']' to close the header");
	p->pos += is_array ? 2 : 1;
	index = toml_table_find(table, p->buffer, p->buffer_length);
	if(is_array)
	{
		if(index == TOML_NOT_FOUND)
		{
			child = toml_table_add(p, table, key_pos);
			if(child == NULL)
				return TOML_FALSE;
			child->type = TOML_TYPE_ARRAY;
			child->flags = TOML_FLAG_TABLE_ARRAY;
		}
		else
		{
			child = table->children[index];
			if(child->type != TOML_TYPE_ARRAY || (child->flags & TOML_FLAG_TABLE_ARRAY) == 0)
				return toml_fail_name(p, start, TOML_ERROR_DUPLICATE, "key ", p->buffer, p->buffer_length, " is already defined and is not an array of tables");
		}
		child = toml_array_add(p, child, start);
		if(child == NULL)
			return TOML_FALSE;
		child->type = TOML_TYPE_TABLE;
		child->flags = TOML_FLAG_DEFINED;
	}
	else if(index == TOML_NOT_FOUND)
	{
		child = toml_table_add(p, table, key_pos);
		if(child == NULL)
			return TOML_FALSE;
		child->type = TOML_TYPE_TABLE;
		child->flags = TOML_FLAG_DEFINED;
	}
	else
	{
		/* only a table created as the parent of an earlier header may be
		 * defined now */
		child = table->children[index];
		if(child->type != TOML_TYPE_TABLE || child->flags != TOML_FLAG_IMPLICIT)
			return toml_fail_name(p, start, TOML_ERROR_DUPLICATE, "table ", p->buffer, p->buffer_length, " is defined more than once");
		child->flags = TOML_FLAG_DEFINED;
	}
	p->table = child;
	return toml_expect_line_end(p, "expected a newline after the table header");
}

static int toml_parse_document(TomlParser *p)
{
	int c;

	for(;;)
	{
		toml_skip_ws(p);
		c = toml_peek(p, 0);
		if(c == -1)
			return TOML_TRUE;
		if(c == '#')
		{
			if(!toml_skip_comment(p))
				return TOML_FALSE;
		}
		else if(c == '\n')
			p->pos++;
		else if(c == '\r')
		{
			if(toml_peek(p, 1) != '\n')
				return toml_fail(p, p->pos, TOML_ERROR_SYNTAX, "carriage return without a line feed");
			p->pos += 2;
		}
		else if(c == '[')
		{
			if(!toml_parse_header(p))
				return TOML_FALSE;
		}
		else if(!toml_parse_keyval(p, p->table) ||
			!toml_expect_line_end(p, "expected a newline after the value"))
			return TOML_FALSE;
	}
}

/* ======================================================================== */
/* public API                                                               */
/* ======================================================================== */

static void toml_parser_init(TomlParser *p, const char *text, size_t length, TomlError *error)
{
	p->text = (const unsigned char *)(text != NULL ? text : "");
	p->length = text != NULL ? length : 0;
	p->pos = 0;
	p->start = 0;
	p->root = NULL;
	p->table = NULL;
	p->buffer = NULL;
	p->buffer_length = 0;
	p->buffer_capacity = 0;
	p->error = error;
	p->failed = TOML_FALSE;
}

TomlValue *toml_parse(const char *text, size_t length, TomlError *error)
{
	TomlParser p;
	int ok;

	toml_error_set(error, TOML_OK, 0, 0, "");
	if(text == NULL && length != 0)
	{
		toml_error_set(error, TOML_ERROR_IO, 0, 0, "no text to parse");
		return NULL;
	}
	toml_parser_init(&p, text, length, error);
	p.root = toml_value_new(TOML_TYPE_TABLE, 0);
	if(p.root == NULL)
	{
		toml_error_set(error, TOML_ERROR_NOMEM, 0, 0, "out of memory");
		return NULL;
	}
	p.table = p.root;
	/* a byte order mark is allowed at the very start, and ignored */
	if(p.length >= 3 && p.text[0] == 0xEF && p.text[1] == 0xBB && p.text[2] == 0xBF)
		p.pos = p.start = 3;
	ok = toml_check_utf8(&p) && toml_parse_document(&p);
	free(p.buffer);
	if(!ok)
	{
		toml_value_free(p.root);
		return NULL;
	}
	return p.root;
}

#define TOML_READ_CHUNK 65536

TomlValue *toml_parse_stream(FILE *stream, TomlError *error)
{
	size_t used, capacity, got;
	char *data, *grown;
	TomlValue *root;

	used = 0;
	capacity = TOML_READ_CHUNK;
	data = (char *)malloc(capacity);
	if(data == NULL)
	{
		toml_error_set(error, TOML_ERROR_NOMEM, 0, 0, "out of memory");
		return NULL;
	}
	for(;;)
	{
		if(capacity - used < TOML_READ_CHUNK)
		{
			grown = capacity <= ((size_t)-1) / 2 ? (char *)realloc(data, capacity * 2) : NULL;
			if(grown == NULL)
			{
				free(data);
				toml_error_set(error, TOML_ERROR_NOMEM, 0, 0, "out of memory");
				return NULL;
			}
			data = grown;
			capacity *= 2;
		}
		got = fread(data + used, 1, TOML_READ_CHUNK, stream);
		used += got;
		if(got < TOML_READ_CHUNK)
			break;
	}
	if(ferror(stream))
	{
		free(data);
		toml_error_set(error, TOML_ERROR_IO, 0, 0, "read error");
		return NULL;
	}
	root = toml_parse(data, used, error);
	free(data);
	return root;
}

TomlValue *toml_parse_file(const char *path, TomlError *error)
{
	TomlValue *root;
	FILE *file;

	file = fopen(path, "rb");
	if(file == NULL)
	{
		toml_error_set(error, TOML_ERROR_IO, 0, 0, "cannot open the file");
		return NULL;
	}
	root = toml_parse_stream(file, error);
	fclose(file);
	return root;
}

void toml_free(TomlValue *root)
{
	if(root != NULL)
		toml_value_free(root);
}

const char *toml_status_string(TomlStatus status)
{
	switch(status)
	{
		case TOML_OK :
			return "ok";
		case TOML_ERROR_NOMEM :
			return "out of memory";
		case TOML_ERROR_IO :
			return "input/output error";
		case TOML_ERROR_SYNTAX :
			return "syntax error";
		case TOML_ERROR_ENCODING :
			return "invalid encoding";
		case TOML_ERROR_DUPLICATE :
			return "duplicate definition";
		case TOML_ERROR_RANGE :
			return "value out of range";
		case TOML_ERROR_DEPTH :
			return "nesting too deep";
	}
	return "unknown error";
}

TomlType toml_type(const TomlValue *value)
{
	if(value == NULL)
		return TOML_TYPE_NONE;
	return value->type;
}

const char *toml_type_name(TomlType type)
{
	switch(type)
	{
		case TOML_TYPE_NONE :
			return "none";
		case TOML_TYPE_TABLE :
			return "table";
		case TOML_TYPE_ARRAY :
			return "array";
		case TOML_TYPE_STRING :
			return "string";
		case TOML_TYPE_INTEGER :
			return "integer";
		case TOML_TYPE_FLOAT :
			return "float";
		case TOML_TYPE_BOOLEAN :
			return "bool";
		case TOML_TYPE_OFFSET_DATETIME :
			return "datetime";
		case TOML_TYPE_LOCAL_DATETIME :
			return "datetime-local";
		case TOML_TYPE_LOCAL_DATE :
			return "date-local";
		case TOML_TYPE_LOCAL_TIME :
			return "time-local";
	}
	return "none";
}

size_t toml_table_count(const TomlValue *table)
{
	if(table == NULL || table->type != TOML_TYPE_TABLE)
		return 0;
	return table->count;
}

const char *toml_table_key(const TomlValue *table, size_t index, size_t *length)
{
	if(table == NULL || table->type != TOML_TYPE_TABLE || index >= table->count)
		return NULL;
	if(length != NULL)
		*length = table->key_lengths[index];
	return table->keys[index];
}

const TomlValue *toml_table_value(const TomlValue *table, size_t index)
{
	if(table == NULL || table->type != TOML_TYPE_TABLE || index >= table->count)
		return NULL;
	return table->children[index];
}

const TomlValue *toml_table_get(const TomlValue *table, const char *key)
{
	size_t index;

	if(table == NULL || table->type != TOML_TYPE_TABLE || key == NULL)
		return NULL;
	index = toml_table_find(table, key, strlen(key));
	if(index == TOML_NOT_FOUND)
		return NULL;
	return table->children[index];
}

size_t toml_array_count(const TomlValue *array)
{
	if(array == NULL || array->type != TOML_TYPE_ARRAY)
		return 0;
	return array->count;
}

const TomlValue *toml_array_get(const TomlValue *array, size_t index)
{
	if(array == NULL || array->type != TOML_TYPE_ARRAY || index >= array->count)
		return NULL;
	return array->children[index];
}

const TomlValue *toml_lookup(const TomlValue *root, const char *path)
{
	const TomlValue *value;
	TomlParser p;
	size_t index, digit_value, found;
	int c, ok;

	if(path == NULL)
		return NULL;
	toml_parser_init(&p, path, strlen(path), NULL);
	value = root;
	ok = TOML_TRUE;
	toml_skip_ws(&p);
	while(ok && value != NULL && p.pos < p.length)
	{
		c = toml_peek(&p, 0);
		if(c == '[')
		{
			/* [N]: array index */
			p.pos++;
			toml_skip_ws(&p);
			if(!toml_is_digit(toml_peek(&p, 0)))
				ok = TOML_FALSE;
			index = 0;
			while(ok && toml_is_digit(c = toml_peek(&p, 0)))
			{
				digit_value = (size_t)(c - '0');
				if(index > (((size_t)-1) - digit_value) / 10)
					ok = TOML_FALSE;
				else
					index = index * 10 + digit_value;
				p.pos++;
			}
			toml_skip_ws(&p);
			if(!ok || !toml_expect_char(&p, ']'))
				ok = TOML_FALSE;
			else
				value = toml_array_get(value, index);
		}
		else if(!toml_parse_simple_key(&p))
			ok = TOML_FALSE;
		else if(value->type != TOML_TYPE_TABLE)
			value = NULL;
		else
		{
			found = toml_table_find(value, p.buffer != NULL ? p.buffer : "", p.buffer_length);
			value = found == TOML_NOT_FOUND ? NULL : value->children[found];
		}
		toml_skip_ws(&p);
		/* between parts: '.' before a key, or straight into '[' */
		if(ok && toml_peek(&p, 0) == '.')
		{
			p.pos++;
			toml_skip_ws(&p);
			c = toml_peek(&p, 0);
			if(c == -1 || c == '[' || c == '.')
				ok = TOML_FALSE;
		}
		else if(ok && p.pos < p.length && toml_peek(&p, 0) != '[')
			ok = TOML_FALSE;
	}
	free(p.buffer);
	return ok ? value : NULL;
}

int toml_get_string(const TomlValue *value, const char **text, size_t *length)
{
	if(value == NULL || value->type != TOML_TYPE_STRING)
		return TOML_FALSE;
	*text = value->string;
	if(length != NULL)
		*length = value->string_length;
	return TOML_TRUE;
}

int toml_get_integer(const TomlValue *value, toml_int64 *out)
{
	if(value == NULL || value->type != TOML_TYPE_INTEGER)
		return TOML_FALSE;
	*out = value->integer;
	return TOML_TRUE;
}

int toml_get_float(const TomlValue *value, double *out)
{
	if(value == NULL || value->type != TOML_TYPE_FLOAT)
		return TOML_FALSE;
	*out = value->number;
	return TOML_TRUE;
}

int toml_get_boolean(const TomlValue *value, int *out)
{
	if(value == NULL || value->type != TOML_TYPE_BOOLEAN)
		return TOML_FALSE;
	*out = value->boolean;
	return TOML_TRUE;
}

int toml_get_datetime(const TomlValue *value, TomlDateTime *out)
{
	if(value == NULL)
		return TOML_FALSE;
	if(value->type != TOML_TYPE_OFFSET_DATETIME && value->type != TOML_TYPE_LOCAL_DATETIME &&
		value->type != TOML_TYPE_LOCAL_DATE && value->type != TOML_TYPE_LOCAL_TIME)
		return TOML_FALSE;
	*out = value->datetime;
	return TOML_TRUE;
}

/* ---- formatting -------------------------------------------------------- */

/* Writes value in decimal with at least `width` digits; returns the end. */
static char *toml_put_number(char *out, toml_uint64 value, int width)
{
	char digits[24];
	int n;

	n = 0;
	do
	{
		digits[n++] = (char)('0' + (int)(value % 10));
		value /= 10;
	}while(value > 0);
	while(n < width)
		digits[n++] = '0';
	while(n > 0)
		*out++ = digits[--n];
	return out;
}

void toml_format_integer(toml_int64 value, char *out)
{
	toml_uint64 magnitude;

	if(value < 0)
	{
		*out++ = '-';
		magnitude = (toml_uint64)(-(value + 1)) + 1;
	}
	else
		magnitude = (toml_uint64)value;
	out = toml_put_number(out, magnitude, 1);
	*out = '\0';
}

void toml_format_float(double value, char *out)
{
	toml_uint64 mantissa;
	TomlDecimal d;
	int exponent, i, scientific;
	long point, e;

	if(value != value)
	{
		strcpy(out, "nan");
		return;
	}
	if(toml_is_negative(value))
	{
		*out++ = '-';
		value = -value;
	}
	if(value > DBL_MAX)
	{
		strcpy(out, "inf");
		return;
	}
	if(value == 0.0)
	{
		strcpy(out, "0.0");
		return;
	}
	toml_decompose(value, &mantissa, &exponent);
	toml_decimal_assign(&d, mantissa);
	toml_decimal_shift(&d, exponent - TOML_MANT_BITS);
	toml_decimal_round_shortest(&d, mantissa, exponent);
	/* like Python's repr(): plain notation for 1e-4 <= value < 1e16 */
	point = d.dp;
	scientific = point - 1 < -4 || point - 1 >= 16;
	if(!scientific)
	{
		if(point <= 0)
		{
			*out++ = '0';
			*out++ = '.';
			for(e = point; e < 0; e++)
				*out++ = '0';
			for(i = 0; i < d.nd; i++)
				*out++ = (char)('0' + d.d[i]);
		}
		else
		{
			for(i = 0; i < d.nd || i < point; i++)
			{
				if(i == point)
					*out++ = '.';
				*out++ = (char)('0' + (i < d.nd ? d.d[i] : 0));
			}
			if(point >= d.nd)
			{
				*out++ = '.';
				*out++ = '0';
			}
		}
	}
	else
	{
		*out++ = (char)('0' + d.d[0]);
		if(d.nd > 1)
		{
			*out++ = '.';
			for(i = 1; i < d.nd; i++)
				*out++ = (char)('0' + d.d[i]);
		}
		e = point - 1;
		*out++ = 'e';
		*out++ = e < 0 ? '-' : '+';
		out = toml_put_number(out, (toml_uint64)(e < 0 ? -e : e), 2);
	}
	*out = '\0';
}

int toml_format_datetime(const TomlValue *value, char *out)
{
	const TomlDateTime *dt;
	int has_date, has_time, digits, offset;
	long fraction;

	out[0] = '\0';
	if(value == NULL)
		return TOML_FALSE;
	dt = &value->datetime;
	has_date = value->type == TOML_TYPE_OFFSET_DATETIME || value->type == TOML_TYPE_LOCAL_DATETIME ||
		value->type == TOML_TYPE_LOCAL_DATE;
	has_time = value->type == TOML_TYPE_OFFSET_DATETIME || value->type == TOML_TYPE_LOCAL_DATETIME ||
		value->type == TOML_TYPE_LOCAL_TIME;
	if(!has_date && !has_time)
		return TOML_FALSE;
	if(has_date)
	{
		out = toml_put_number(out, (toml_uint64)dt->year, 4);
		*out++ = '-';
		out = toml_put_number(out, (toml_uint64)dt->month, 2);
		*out++ = '-';
		out = toml_put_number(out, (toml_uint64)dt->day, 2);
		if(has_time)
			*out++ = 'T';
	}
	if(has_time)
	{
		out = toml_put_number(out, (toml_uint64)dt->hour, 2);
		*out++ = ':';
		out = toml_put_number(out, (toml_uint64)dt->minute, 2);
		*out++ = ':';
		out = toml_put_number(out, (toml_uint64)dt->second, 2);
		if(dt->nanosecond > 0)
		{
			/* trailing zeros of the fraction are left out */
			fraction = dt->nanosecond;
			digits = 9;
			while(fraction % 10 == 0)
			{
				fraction /= 10;
				digits--;
			}
			*out++ = '.';
			out = toml_put_number(out, (toml_uint64)fraction, digits);
		}
	}
	if(value->type == TOML_TYPE_OFFSET_DATETIME)
	{
		offset = dt->offset_minutes;
		if(offset == 0)
			*out++ = 'Z';
		else
		{
			*out++ = offset < 0 ? '-' : '+';
			if(offset < 0)
				offset = -offset;
			out = toml_put_number(out, (toml_uint64)(offset / 60), 2);
			*out++ = ':';
			out = toml_put_number(out, (toml_uint64)(offset % 60), 2);
		}
	}
	*out = '\0';
	return TOML_TRUE;
}
