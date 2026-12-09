// Parse a decimal or 0x-prefixed integer without truncation.
static int
parse_uint64(const char *text, uint64 *result)
{
  uint64 value = 0;
  int base = 10;

  if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
    base = 16;
    text += 2;
  }
  if (*text == '\0')
    return -1;
  for (; *text; text++) {
    int digit;
    if (*text >= '0' && *text <= '9')
      digit = *text - '0';
    else if (*text >= 'a' && *text <= 'f')
      digit = *text - 'a' + 10;
    else if (*text >= 'A' && *text <= 'F')
      digit = *text - 'A' + 10;
    else
      return -1;
    if (digit >= base || value > (~0UL - digit) / base)
      return -1;
    value = value * base + digit;
  }
  *result = value;
  return 0;
}
