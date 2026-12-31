import { bagState } from './state';
import { shopFeature } from '../shop/index';
// import { shopState } from '../shop/state';
/* import { shopState } from '../shop/state'; */
import { ByteReader } from '../../packages/wire/src/byte-reader';

export const bagNet = { bagState, shopFeature, ByteReader };
